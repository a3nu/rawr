#include "capture/multiframe/frame_sr/FrameSrMerge.h"

#include <EGL/egl.h>
#include <GLES3/gl31.h>
#include <android/log.h>
#include <rawr/raw_multiframe_output/MultiframeOutputAdapter.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>

#include "capture/multiframe/frame_sr/FrameSr.h"
#include "capture/multiframe/frame_sr/FrameSrGeometry.h"
#include "capture/single/StillEdgeCrop.h"
#include "develop/HotPixelConceal.h"

#define SR_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "RawrCamNative", __VA_ARGS__)

namespace rawrcam::capture::multiframe {
namespace {
// kFreezeCfaOutput | kFreezeCompactTap | kFreezeAsyncReadback: identical codes to the control on both test phones,
// with 1.5 to 3.3 times less GPU time (native/multiframe/merge_mfsr/STAGE20.md).
constexpr unsigned kGlesVariant = 22;
// Working set per input frame and crop pixel (float plane plus registration), and what does not grow with the burst.
constexpr std::uint64_t kBytesPerFramePixel = 6;
constexpr std::uint64_t kBytesPerOutputPixel = 16;
constexpr std::uint64_t kFixedBytes = 256ull << 20;
constexpr std::uint64_t kMaxBytes = 2560ull << 20;

// A context of its own on the calling thread. The display is shared with the app's renderer: never terminated.
class GlesContext {
   public:
    GlesContext() {
        display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display_ == EGL_NO_DISPLAY || !eglInitialize(display_, nullptr, nullptr)) return;
        const EGLint attributes[] = {EGL_RENDERABLE_TYPE, 0x40 /* ES3 */, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
        EGLConfig config{};
        EGLint count = 0;
        if (!eglChooseConfig(display_, attributes, &config, 1, &count) || count != 1) return;
        const EGLint version[] = {0x3098 /* major */, 3, 0x30FB /* minor */, 1, EGL_NONE};
        context_ = eglCreateContext(display_, config, EGL_NO_CONTEXT, version);
        if (context_ == EGL_NO_CONTEXT) return;
        const char* extensions = eglQueryString(display_, EGL_EXTENSIONS);
        if (extensions && std::strstr(extensions, "EGL_KHR_surfaceless_context") &&
            eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, context_)) {
            current_ = true;
        } else {
            const EGLint size[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
            surface_ = eglCreatePbufferSurface(display_, config, size);
            current_ = surface_ != EGL_NO_SURFACE && eglMakeCurrent(display_, surface_, surface_, context_);
        }
        GLint major = 0, minor = 0;
        if (current_) {
            glGetIntegerv(GL_MAJOR_VERSION, &major);
            glGetIntegerv(GL_MINOR_VERSION, &minor);
        }
        ready_ = major * 10 + minor >= 31;
    }
    ~GlesContext() {
        if (current_) eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (surface_ != EGL_NO_SURFACE) eglDestroySurface(display_, surface_);
        if (context_ != EGL_NO_CONTEXT) eglDestroyContext(display_, context_);
        eglReleaseThread();
    }
    GlesContext(const GlesContext&) = delete;
    GlesContext& operator=(const GlesContext&) = delete;
    bool ready() const noexcept { return ready_; }

   private:
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface surface_ = EGL_NO_SURFACE;
    bool current_ = false, ready_ = false;
};

// The frames that share the reference's exposure, capped to the `limit` nearest to it, in capture order.
std::vector<std::size_t> selectFrames(const FrozenBurst& burst, std::size_t limit) {
    const auto& reference = burst.metadata[burst.referenceIndex];
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < burst.metadata.size(); ++i) {
        const auto& m = burst.metadata[i];
        if (m.exposureTimeNs == reference.exposureTimeNs && m.sensitivity == reference.sensitivity &&
            m.postRawSensitivityBoost == reference.postRawSensitivityBoost)
            out.push_back(i);
    }
    const auto distance = [&](std::size_t i) {
        return i > burst.referenceIndex ? i - burst.referenceIndex : burst.referenceIndex - i;
    };
    std::stable_sort(out.begin(), out.end(), [&](std::size_t a, std::size_t b) { return distance(a) < distance(b); });
    if (out.size() > limit) out.resize(limit);
    std::sort(out.begin(), out.end());
    return out;
}

bool run(FrozenBurst& burst, std::uint32_t cfa, unsigned scaleX2, std::uint64_t memAvailable, FrameSrMergeResult& result,
         std::string& reason) {
    const auto begin = std::chrono::steady_clock::now();
    const auto no = [&reason](const char* why) {
        reason = why;
        return false;
    };
    if (!burst.readJournalFrame) return no("no saved frames to read");
    if (burst.quadMerge || burst.ladder) return no("quad and bracketed captures are not supported");
    if (burst.metadata.size() != burst.frames.size() || burst.referenceIndex >= burst.frames.size())
        return no("incomplete frame metadata");
    const auto context = burst.metadata[burst.referenceIndex].cameraContext;
    if (!context || cfa > 3 || context->camera2Cfa < 0 || context->camera2Cfa > 3) return no("not a Bayer sensor");
    const std::uint32_t rawWidth = burst.frames.front().raw.ref.width, rawHeight = burst.frames.front().raw.ref.height;
    const std::uint64_t pixels = std::uint64_t(rawWidth) * rawHeight;
    if (!rawWidth || !rawHeight) return no("unknown frame size");

    const std::uint64_t cropPixels = pixels * 4 / (std::uint64_t(scaleX2) * scaleX2);
    const std::uint64_t fixed = kFixedBytes + pixels * kBytesPerOutputPixel;
    const std::uint64_t budget = std::min(kMaxBytes, memAvailable ? memAvailable / 2 : kMaxBytes / 2);
    const std::uint64_t fit = budget > fixed ? (budget - fixed) / (cropPixels * kBytesPerFramePixel) : 0;
    // 2x needs an effective 7.5 frames of sub-pixel movement; the other scales need four.
    const std::size_t needed = scaleX2 == 4 ? 8 : 4;
    if (fit < needed) return no("not enough free memory");
    const auto selected = selectFrames(burst, std::size_t(std::min<std::uint64_t>(fit, 32)));
    if (selected.size() < needed) return no("too few frames at the same exposure");

    imaging::RawSnapshot scratch;
    std::string readError;
    const auto load = [&](std::size_t i) -> const imaging::RawSnapshot* {
        try {
            const std::size_t index = selected[i];
            burst.readJournalFrame(index, scratch.raw16);
            if (scratch.raw16.size() != std::size_t(pixels) * 2) throw std::runtime_error("saved frame has the wrong size");
            if (burst.repairFrame) burst.repairFrame(index, scratch.raw16.data(), scratch.raw16.size());
            scratch.width = rawWidth;
            scratch.height = rawHeight;
            scratch.packedRowStrideBytes = rawWidth * 2;
            scratch.metadata = burst.metadata[index];
            // The reconstruction has no later chance to remove a listed defect: it would be resampled into its
            // neighbours.
            if (!scratch.metadata.hotPixelMap.empty())
                develop::concealHotPixelsInPackedRaw16(scratch.raw16, rawWidth, rawHeight, scratch.metadata.hotPixelMap);
            keepCroppedEdges(scratch);
            return &scratch;
        } catch (const std::exception& e) {
            readError = e.what();
            return nullptr;
        }
    };
    std::size_t preferred = 0;
    for (std::size_t i = 0; i < selected.size(); ++i)
        if (selected[i] == burst.referenceIndex) preferred = i;
    // The reference's geometry after the lens profile's padded edges are dropped.
    if (!load(preferred)) return no("could not read a saved frame");
    const std::uint32_t width = scratch.width, height = scratch.height;
    const auto edgeContext = scratch.metadata.cameraContext;
    const auto area = frame_sr::imageArea(edgeContext->geometry, width, height);

    const float white = burst.metadata[burst.referenceIndex].effectiveWhiteLevel;
    const float codeScale = rawr::raw_multiframe_output::sixteenBitCodeScale(white);
    float equivalentMm = 24.0f;  // only sizes the alignment search when the lens reports nothing
    const auto& sensor = edgeContext->sensorPhysicalSizeMm;
    const auto focal = burst.metadata[burst.referenceIndex].focalLengthMm;
    if (focal && *focal > 0 && sensor[0] > 0 && sensor[1] > 0)
        equivalentMm = std::clamp(*focal * std::hypot(36.0f, 24.0f) / std::hypot(sensor[0], sensor[1]), 1.0f, 1000.0f);

    frame_sr::Request request;
    request.load = load;
    request.loadCount = selected.size();
    request.preferred = preferred;
    request.cfa = cfa;
    request.scaleX2 = scaleX2;
    request.equivalentMm = equivalentMm;
    request.ordinaryBayer = true;
    request.areaLeft = area.left;
    request.areaTop = area.top;
    request.areaWidth = area.width;
    request.areaHeight = area.height;
    request.codeScale = codeScale;
    request.useGles = true;
    request.glesVariant = kGlesVariant;

    GlesContext gles;
    if (!gles.ready()) return no("no OpenGL ES 3.1 context");
    frame_sr::Result merged;
    switch (frame_sr::merge(request, merged)) {
        case frame_sr::Status::Ok:
            break;
        case frame_sr::Status::LowSupport:
            return no("too little usable movement between frames for this zoom");
        case frame_sr::Status::Invalid:
            return no("unsupported frame size or metadata");
        case frame_sr::Status::Cancelled:
            return no("cancelled");
        case frame_sr::Status::Failed:
            return no(readError.empty() ? "reconstruction failed" : "could not read a saved frame");
    }
    scratch.raw16 = {};

    const std::size_t referenceIndex = selected[merged.reference];
    const frame_sr::Area crop{merged.left, merged.top, merged.cropWidth, merged.cropHeight};
    auto frame = std::make_shared<imaging::RawSnapshot>();
    frame->metadata = burst.metadata[referenceIndex];
    frame->requestId = 0;
    frame->timestampNs = frame->metadata.timestampNs;
    frame->width = merged.width;
    frame->height = merged.height;
    frame->packedRowStrideBytes = merged.width * 2;
    frame->sourceRowStrideBytes = std::int32_t(merged.width * 2);
    frame->sourcePixelStrideBytes = 2;
    frame->colorState = burst.colors.size() == burst.frames.size() ? burst.colors[referenceIndex] : burst.referenceColor;
    frame->raw16 = std::move(merged.pixels);
    auto& m = frame->metadata;
    m.cameraContext = frame_sr::croppedContext(*edgeContext, width, height, crop, merged.width, merged.height);
    m.scalerCropRegion = m.rawCropRegion = m.cameraContext->geometry.activeArray;
    if (!m.lensShadingMap.empty()) {
        m.lensShadingMap = frame_sr::cropShadingMap(m.lensShadingMap, m.lensShadingMapWidth, m.lensShadingMapHeight, area, crop);
        if (m.lensShadingMap.empty()) m.lensShadingMapWidth = m.lensShadingMapHeight = 0;
    }
    // Sensor coordinates and the single-frame noise model no longer describe these pixels.
    m.hotPixelMap.clear();
    m.sensorNoiseProfile.clear();
    for (auto& black : m.blackLevelPhysicalRggb) black *= codeScale;
    m.effectiveWhiteLevel *= codeScale;

    result.frame = std::move(frame);
    result.frames = std::uint32_t(selected.size());
    result.usable = merged.usable;
    result.referenceIndex = std::uint32_t(referenceIndex);
    result.cropWidth = merged.cropWidth;
    result.cropHeight = merged.cropHeight;
    result.coverage = merged.coverage;
    result.codeScale = codeScale;
    result.prepareMs = merged.prepareMs;
    result.alignMs = merged.alignMs;
    result.renderMs = merged.renderMs + merged.convertMs;
    result.totalMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    SR_LOGI("FRAME_SR frames=%u/%zu usable=%u reference=%u coverage=%.3f scaleX2=%u out=%ux%u crop=%ux%u "
            "prepareMs=%.0f alignMs=%.0f renderMs=%.0f totalMs=%.0f",
            result.frames, burst.frames.size(), result.usable, result.referenceIndex, result.coverage, scaleX2,
            merged.width, merged.height, merged.cropWidth, merged.cropHeight, result.prepareMs, result.alignMs,
            result.renderMs, result.totalMs);
    return true;
}
}  // namespace

bool mergeFrameSr(FrozenBurst& burst, std::uint32_t cfa, unsigned scaleX2, std::uint64_t memAvailableBytes,
                  FrameSrMergeResult& result, std::string& reason) noexcept {
    try {
        if (run(burst, cfa, scaleX2, memAvailableBytes, result, reason)) return true;
    } catch (const std::exception& e) {
        reason = e.what();
    } catch (...) {
        reason = "unexpected error";
    }
    SR_LOGI("FRAME_SR_NOT_USED scaleX2=%u reason=%s", scaleX2, reason.c_str());
    return false;
}

}  // namespace rawrcam::capture::multiframe

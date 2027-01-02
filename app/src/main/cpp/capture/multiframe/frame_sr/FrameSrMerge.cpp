#include "capture/multiframe/frame_sr/FrameSrMerge.h"

#include <EGL/egl.h>
#include <GLES3/gl31.h>
#include <android/log.h>
#include <rawr/raw_multiframe_output/MultiframeOutputAdapter.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <vector>

#include "capture/multiframe/frame_sr/FineDetail.h"
#include "capture/multiframe/frame_sr/FrameSr.h"
#include "capture/multiframe/frame_sr/FrameSrGeometry.h"
#include "capture/multiframe/frame_sr/MosaicLayout.h"
#include "capture/multiframe/frame_sr/QuadSamples.h"
#include "capture/single/StillCfaRemosaic.h"
#include "capture/single/StillEdgeCrop.h"
#include "develop/HotPixelConceal.h"
#include "geometry/CfaPattern.h"

#define SR_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "RawrCamNative", __VA_ARGS__)

namespace rawrcam::capture::multiframe {
namespace {
// kFreezeCompactTap | kFreezeAsyncReadback: the variant measured on both test phones
// (native/multiframe/merge_mfsr/STAGE20.md) less its CFA-only readback, as the DNG keeps all three colours.
constexpr unsigned kGlesVariant = 20;
// Working set per input frame and sensor pixel (float plane plus registration), per output pixel (three 16-bit
// colours), and what does not grow with the burst.
constexpr std::uint64_t kBytesPerFramePixel = 6;
// The colour of the burst (Tint), once per sensor pixel, and the strips it is solved in.
constexpr std::uint64_t kBytesPerPixel = 4;
constexpr std::uint64_t kBytesPerOutputPixel = 6;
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

// Auto exposure may still be settling during a burst: a small difference is scaled out.
constexpr double kExposureTolerance = 0.05;

// The reference's exposure over frame i's. The post-RAW boost is not in the samples.
double exposureGain(const FrozenBurst& burst, std::size_t i) {
    const auto light = [](const metadata::FrameMetadataSnapshot& m) { return double(m.exposureTimeNs) * m.sensitivity; };
    const double frame = light(burst.metadata[i]);
    return frame > 0 ? light(burst.metadata[burst.referenceIndex]) / frame : 0.0;
}

// What makes grey equal in the three colours: the camera's neutral point, or else its white balance gains.
std::array<float, 3> whiteBalance(const metadata::FrameMetadataSnapshot& m) {
    const auto& n = m.neutralColorPoint;
    const auto& g = m.colorCorrectionGainsRggb;
    const float green = 0.5f * (g[1] + g[2]);
    for (const auto& b : {std::array<float, 3>{n[1] / n[0], 1.0f, n[1] / n[2]},
                          std::array<float, 3>{g[0] / green, 1.0f, g[3] / green}})
        if (std::isfinite(b[0]) && std::isfinite(b[2]) && b[0] >= 0.25f && b[0] <= 8.0f && b[2] >= 0.25f &&
            b[2] <= 8.0f && (b[0] != 1.0f || b[2] != 1.0f))
            return b;
    return {1.0f, 1.0f, 1.0f};
}

// The frames with the reference's exposure, or nearly, capped to the `limit` nearest to it, in capture order. With
// `spread` they are instead taken from the whole burst: only time shows what is behind a moving thing.
std::vector<std::size_t> selectFrames(const FrozenBurst& burst, std::size_t limit, bool spread) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < burst.metadata.size(); ++i)
        if (i == burst.referenceIndex || std::abs(exposureGain(burst, i) - 1.0) <= kExposureTolerance) out.push_back(i);
    const auto distance = [&](std::size_t i) {
        return i > burst.referenceIndex ? i - burst.referenceIndex : burst.referenceIndex - i;
    };
    if (spread && out.size() > limit && limit > 1) {
        std::vector<std::size_t> others;
        for (const std::size_t i : out)
            if (i != burst.referenceIndex) others.push_back(i);
        out = {burst.referenceIndex};
        for (std::size_t k = 0; k + 1 < limit; ++k) out.push_back(others[(2 * k + 1) * others.size() / (2 * (limit - 1))]);
    }
    std::stable_sort(out.begin(), out.end(), [&](std::size_t a, std::size_t b) { return distance(a) < distance(b); });
    if (out.size() > limit) out.resize(limit);
    std::sort(out.begin(), out.end());
    return out;
}

// A rectangle of the reference frame, with the geometry that goes with it.
struct Source {
    std::uint32_t width = 0, height = 0;  // after the lens profile's padded edges are dropped
    std::shared_ptr<const metadata::CameraContextMetadata> context;
    frame_sr::Area area;
};

// The reference's metadata for an output that shows `crop` of it.
void describe(imaging::RawSnapshot& frame, const FrozenBurst& burst, std::size_t referenceIndex, const Source& source,
              const frame_sr::Area& crop) {
    frame.metadata = burst.metadata[referenceIndex];
    frame.requestId = 0;
    frame.timestampNs = frame.metadata.timestampNs;
    frame.sourceRowStrideBytes = std::int32_t(frame.packedRowStrideBytes);
    frame.sourcePixelStrideBytes = std::int32_t(frame.samplesPerPixel * 2);
    frame.colorState = burst.colors.size() == burst.frames.size() ? burst.colors[referenceIndex] : burst.referenceColor;
    auto& m = frame.metadata;
    m.cameraContext = frame_sr::croppedContext(*source.context, source.width, source.height, crop, frame.width, frame.height);
    m.scalerCropRegion = m.rawCropRegion = m.cameraContext->geometry.activeArray;
    if (!m.lensShadingMap.empty()) {
        m.lensShadingMap =
            frame_sr::cropShadingMap(m.lensShadingMap, m.lensShadingMapWidth, m.lensShadingMapHeight, source.area, crop);
        if (m.lensShadingMap.empty()) m.lensShadingMapWidth = m.lensShadingMapHeight = 0;
    }
    m.hotPixelMap.clear();  // sensor coordinates
}

// Reads frames of the burst one at a time, ready for the reconstruction.
class FrameReader {
   public:
    FrameReader(FrozenBurst& burst, std::uint32_t width, std::uint32_t height)
        : burst_(burst), width_(width), height_(height), quad_(burst.quadMerge) {
        // The samples themselves decide: a camera can already have turned its quad pixels into Bayer, or not have.
        try {
            burst_.readJournalFrame(burst_.referenceIndex, scratch_.raw16);
            if (scratch_.raw16.size() == std::size_t(width_) * height_ * 2)
                if (const auto found = frame_sr::mosaicOf(scratch_.raw16.data(), width_, height_, width_ * 2);
                    found != frame_sr::Mosaic::Unclear)
                    quad_ = found == frame_sr::Mosaic::Quad;
        } catch (...) {
        }
        if (width_ % 4 || height_ % 4) quad_ = false;
        if (quad_ != burst.quadMerge)
            SR_LOGI("FRAME_SR_MOSAIC expected=%s found=%s", burst.quadMerge ? "quad" : "bayer", quad_ ? "quad" : "bayer");
    }
    bool quad() const noexcept { return quad_; }

    // The sharpest frame within a quarter of a second of the chosen reference, when it is clearly sharper: a reference
    // from a moment of movement would blur the whole photo. The base DNG follows.
    void chooseReference(std::uint32_t cfa) {
        constexpr std::int64_t kNear = 250'000'000;
        constexpr double kClearly = 1.05;
        const auto time = [&](std::size_t i) { return std::int64_t(burst_.metadata[i].timestampNs); };
        const std::size_t chosen = burst_.referenceIndex;
        const auto detail = [&](std::size_t i) {
            try {
                burst_.readJournalFrame(i, scratch_.raw16);
                if (scratch_.raw16.size() == std::size_t(width_) * height_ * 2)
                    return frame_sr::fineDetail(reinterpret_cast<const std::uint16_t*>(scratch_.raw16.data()), width_,
                                                height_, cfa, quad_);
            } catch (...) {
            }
            return 0.0;
        };
        const double first = detail(chosen);
        double best = first * kClearly;
        std::size_t sharpest = chosen;
        for (std::size_t i = 0; i < burst_.metadata.size(); ++i) {
            if (i == chosen || std::abs(time(i) - time(chosen)) > kNear ||
                std::abs(exposureGain(burst_, i) - 1.0) > 0.01)
                continue;
            if (const double d = detail(i); d > best) {
                best = d;
                sharpest = i;
            }
        }
        if (sharpest == chosen) return;
        SR_LOGI("FRAME_SR_REFERENCE from=%zu to=%zu detail=%.1f/%.1f", chosen, sharpest, first, best);
        burst_.referenceIndex = std::uint32_t(sharpest);
        burst_.referenceMetadata = burst_.metadata[sharpest];
        if (burst_.colors.size() == burst_.metadata.size()) burst_.referenceColor = burst_.colors[sharpest];
    }

    // `bayer`: a quad frame is remosaiced.
    const imaging::RawSnapshot* read(std::size_t index, bool bayer = false) noexcept {
        try {
            const std::size_t bytes = std::size_t(width_) * height_ * 2;
            burst_.readJournalFrame(index, scratch_.raw16);
            if (scratch_.raw16.size() != bytes) throw std::runtime_error("saved frame has the wrong size");
            if (burst_.repairFrame && !quad_) burst_.repairFrame(index, scratch_.raw16.data(), scratch_.raw16.size());
            scratch_.width = width_;
            scratch_.height = height_;
            scratch_.packedRowStrideBytes = width_ * 2;
            scratch_.metadata = burst_.metadata[index];
            // The reconstruction has no later chance to remove a listed defect: it would be resampled into its
            // neighbours.
            if (quad_) {
                samples_.correct(scratch_.raw16, width_, height_, scratch_.metadata);
                if (bayer) {
                    const auto& black = scratch_.metadata.blackLevelPhysicalRggb;
                    (void)capture::quadMergeBayerBase(scratch_.raw16, width_, height_, *scratch_.metadata.cameraContext,
                                                      0.25f * (black[0] + black[1] + black[2] + black[3]), nullptr);
                } else {
                    alignEdges();
                }
            } else if (!scratch_.metadata.hotPixelMap.empty())
                develop::concealHotPixelsInPackedRaw16(scratch_.raw16, width_, height_, scratch_.metadata.hotPixelMap);
            keepCroppedEdges(scratch_);
            return &scratch_;
        } catch (const std::exception& e) {
            SR_LOGI("FRAME_SR_READ_FAILED frame=%zu %s", index, e.what());
            return nullptr;
        } catch (...) {
            return nullptr;
        }
    }
    void release() { std::vector<std::uint8_t>().swap(scratch_.raw16); }

   private:
    // The lens profile's padded edges move inwards to whole periods of the quad mosaic.
    void alignEdges() {
        const auto& context = scratch_.metadata.cameraContext;
        if (!context || (context->cropLeft | context->cropTop) % 4 == 0) return;
        auto aligned = std::make_shared<metadata::CameraContextMetadata>(*context);
        aligned->cropLeft = (aligned->cropLeft + 3) / 4 * 4;
        aligned->cropTop = (aligned->cropTop + 3) / 4 * 4;
        scratch_.metadata.cameraContext = std::move(aligned);
    }

    FrozenBurst& burst_;
    std::uint32_t width_, height_;
    bool quad_;
    QuadSamples samples_;
    imaging::RawSnapshot scratch_;
};

Source sourceOf(const imaging::RawSnapshot& frame, bool quad) {
    auto area = frame_sr::imageArea(frame.metadata.cameraContext->geometry, frame.width, frame.height);
    if (quad) {  // whole periods of the mosaic
        const auto left = (area.left + 3) / 4 * 4, top = (area.top + 3) / 4 * 4;
        area = {left, top, area.width - (left - area.left), area.height - (top - area.top)};
    }
    return {frame.width, frame.height, frame.metadata.cameraContext, area};
}

const char* supportNote(frame_sr::Support support) {
    switch (support) {
        case frame_sr::Support::Full:
            return "";
        case frame_sr::Support::Limited:
            return "Too little movement between the frames for the full added detail";
        case frame_sr::Support::Few:
            return "Fewer than four frames could be used, so little detail is added";
        case frame_sr::Support::Single:
            return "Only one frame could be used, enlarged without added detail";
    }
    return "";
}

// One attempt with at most `limit` frames.
bool reconstruct(FrozenBurst& burst, FrameReader& reader, const Source& source, std::uint32_t cfa,
                 const FrameSrOptions& options, FrameSrEngine engine, std::size_t limit, FrameSrMergeResult& result) {
    const auto& referenceMetadata = burst.metadata[burst.referenceIndex];
    const auto selected = selectFrames(burst, limit, options.motion == frame_sr::Motion::Remove);
    frame_sr::Request request;
    request.load = [&](std::size_t i) { return reader.read(selected[i]); };
    request.loadCount = selected.size();
    for (std::size_t i = 0; i < selected.size(); ++i)
        if (selected[i] == burst.referenceIndex) request.preferred = i;
    for (const std::size_t i : selected)
        request.gains.push_back(i == burst.referenceIndex ? 1.0f : float(exposureGain(burst, i)));
    request.cfa = cfa;
    request.balance = whiteBalance(referenceMetadata);
    request.scaleX2 = options.scaleX2;
    request.quad = reader.quad();
    request.knownMosaic = true;
    request.linearRgb = true;
    request.deblur = true;
    request.strict = options.strict;
    request.motion = options.motion;
    request.areaLeft = source.area.left;
    request.areaTop = source.area.top;
    request.areaWidth = source.area.width;
    request.areaHeight = source.area.height;
    const float codeScale = rawr::raw_multiframe_output::sixteenBitCodeScale(referenceMetadata.effectiveWhiteLevel);
    request.codeScale = codeScale;
    request.equivalentMm = 24.0f;  // only sizes the alignment search when the lens reports nothing
    const auto& sensor = source.context->sensorPhysicalSizeMm;
    const auto focal = referenceMetadata.focalLengthMm;
    if (focal && *focal > 0 && sensor[0] > 0 && sensor[1] > 0)
        request.equivalentMm =
            std::clamp(*focal * std::hypot(36.0f, 24.0f) / std::hypot(sensor[0], sensor[1]), 1.0f, 1000.0f);

    const auto enter = [&](FrameSrEngine next) {
        if (options.entering) options.entering(next);
    };
    std::optional<GlesContext> gles;
    if (engine == FrameSrEngine::Gpu) {
        enter(FrameSrEngine::Gpu);
        gles.emplace();
        request.useGles = gles->ready();
        request.glesVariant = kGlesVariant;
        request.beforeCpu = [&] { enter(FrameSrEngine::Cpu); };
    }
    if (!request.useGles) enter(FrameSrEngine::Cpu);
    frame_sr::Result merged;
    if (frame_sr::merge(request, merged) != frame_sr::Status::Ok) return false;
    reader.release();

    const std::size_t referenceIndex = selected[merged.reference];
    auto frame = std::make_shared<imaging::RawSnapshot>();
    frame->width = merged.width;
    frame->height = merged.height;
    frame->samplesPerPixel = 3;
    frame->packedRowStrideBytes = merged.width * 6;
    frame->raw16 = std::move(merged.pixels);
    describe(*frame, burst, referenceIndex, source, {merged.left, merged.top, merged.cropWidth, merged.cropHeight});
    auto& m = frame->metadata;
    m.sensorNoiseProfile.clear();  // describes a single frame
    auto& black = m.blackLevelPhysicalRggb;
    black[1] = black[2] = 0.5f * (black[1] + black[2]);
    for (auto& level : black) level *= codeScale;
    m.effectiveWhiteLevel *= codeScale;

    result.frame = std::move(frame);
    result.engine = merged.cpu ? FrameSrEngine::Cpu : FrameSrEngine::Gpu;
    result.motion = merged.motion;
    result.note = supportNote(merged.support);
    result.frames = std::uint32_t(selected.size());
    result.usable = merged.usable;
    result.blurred = merged.blurred;
    result.referenceIndex = std::uint32_t(referenceIndex);
    result.cropWidth = merged.cropWidth;
    result.cropHeight = merged.cropHeight;
    result.coverage = merged.coverage;
    result.quad = reader.quad();
    result.prepareMs = merged.prepareMs;
    result.alignMs = merged.alignMs;
    result.colourMs = merged.colourMs;
    result.renderMs = merged.renderMs + merged.convertMs + merged.deblurMs;
    return true;
}

// The reference frame alone: the same view at the sensor's own size, in sensor codes.
bool keepBase(FrozenBurst& burst, FrameReader& reader, FrameSrMergeResult& result) {
    const auto* raw = reader.read(burst.referenceIndex, true);
    if (!raw) return false;
    const Source source = sourceOf(*raw, false);
    const auto crop = source.area;
    auto frame = std::make_shared<imaging::RawSnapshot>();
    frame->width = crop.width;
    frame->height = crop.height;
    frame->packedRowStrideBytes = crop.width * 2;
    frame->raw16.resize(std::size_t(frame->packedRowStrideBytes) * crop.height);
    for (std::uint32_t y = 0; y < crop.height; ++y)
        std::memcpy(frame->raw16.data() + std::size_t(y) * frame->packedRowStrideBytes,
                    raw->raw16.data() + std::size_t(y + crop.top) * raw->packedRowStrideBytes + std::size_t(crop.left) * 2,
                    frame->packedRowStrideBytes);
    describe(*frame, burst, burst.referenceIndex, source, crop);
    result.frame = std::move(frame);
    result.engine = FrameSrEngine::Base;
    result.note = "The reconstruction failed: this is the base frame at its normal size";
    result.frames = result.usable = 1;
    result.referenceIndex = burst.referenceIndex;
    result.cropWidth = crop.width;
    result.cropHeight = crop.height;
    return true;
}

bool run(FrozenBurst& burst, std::uint32_t cfa, const FrameSrOptions& options, FrameSrMergeResult& result,
         std::string& reason) {
    const auto begin = std::chrono::steady_clock::now();
    if (!burst.readJournalFrame || burst.frames.empty() || burst.metadata.size() != burst.frames.size() ||
        burst.referenceIndex >= burst.frames.size() || !burst.metadata[burst.referenceIndex].cameraContext ||
        options.scaleX2 < 2 || options.scaleX2 > 4) {
        reason = "the saved burst is incomplete";
        return false;
    }
    const auto& ref = burst.frames[burst.referenceIndex].raw.ref;
    FrameReader reader(burst, ref.width, ref.height);
    reader.chooseReference(cfa);
    bool done = false;
    std::size_t limit = 0;
    if (options.engine != FrameSrEngine::Base) {
        if (const auto* raw = reader.read(burst.referenceIndex)) {
            const Source source = sourceOf(*raw, reader.quad());
            limit = frameSrFrameLimit(ref.width, ref.height, options.scaleX2, options.memAvailableBytes);
            // A failed attempt is retried with far less memory.
            std::size_t tried = 0;
            for (const std::size_t frames : {limit, std::size_t(4), std::size_t(1)}) {
                if (done || frames > limit || frames == tried) continue;
                tried = frames;
                done = reconstruct(burst, reader, source, cfa, options, options.engine, frames, result);
                if (!done) SR_LOGI("FRAME_SR_ATTEMPT_FAILED frames=%zu", frames);
            }
        }
    }
    if (!done) {
        if (options.entering) options.entering(FrameSrEngine::Base);
        if (!keepBase(burst, reader, result)) {
            reason = "could not read the saved frames";
            return false;
        }
    }
    if (done && result.frames < std::min<std::size_t>(burst.frames.size(), 8) && result.frames >= limit)
        result.note += std::string(result.note.empty() ? "" : ". ") + "Free memory limited the frames";
    if (done && result.engine == FrameSrEngine::Cpu)
        result.note += std::string(result.note.empty() ? "" : ". ") + "Reconstructed on the processor";
    result.totalMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    SR_LOGI("FRAME_SR engine=%d mosaic=%s frames=%u/%zu usable=%u blurred=%u reference=%u coverage=%.3f scaleX2=%u out=%ux%u crop=%ux%u "
            "prepareMs=%.0f alignMs=%.0f colourMs=%.0f renderMs=%.0f totalMs=%.0f note=%s",
            int(result.engine), reader.quad() ? "quad" : "bayer", result.frames, burst.frames.size(), result.usable, result.blurred, result.referenceIndex, result.coverage,
            options.scaleX2, result.frame->width, result.frame->height, result.cropWidth, result.cropHeight,
            result.prepareMs, result.alignMs, result.colourMs, result.renderMs, result.totalMs, result.note.c_str());
    return true;
}
}  // namespace

std::uint32_t frameSrFrameLimit(std::uint32_t rawWidth, std::uint32_t rawHeight, unsigned scaleX2,
                                std::uint64_t memAvailableBytes) noexcept {
    const std::uint64_t pixels = std::uint64_t(rawWidth) * rawHeight;
    if (!pixels || scaleX2 < 2) return 1;
    const std::uint64_t outputPixels = pixels * scaleX2 * scaleX2 / 4;
    const std::uint64_t fixed = kFixedBytes + pixels * kBytesPerPixel + outputPixels * kBytesPerOutputPixel;
    const std::uint64_t budget = std::min(kMaxBytes, memAvailableBytes ? memAvailableBytes / 2 : kMaxBytes / 2);
    const std::uint64_t fit = budget > fixed ? (budget - fixed) / (pixels * kBytesPerFramePixel) : 0;
    return std::uint32_t(std::clamp<std::uint64_t>(fit, 1, 30));
}

bool mergeFrameSr(FrozenBurst& burst, std::uint32_t cfa, const FrameSrOptions& options, FrameSrMergeResult& result,
                  std::string& reason) noexcept {
    try {
        return run(burst, cfa, options, result, reason);
    } catch (const std::exception& e) {
        reason = e.what();
    } catch (...) {
        reason = "unexpected error";
    }
    SR_LOGI("FRAME_SR_FAILED reason=%s", reason.c_str());
    return false;
}

std::shared_ptr<imaging::RawSnapshot> mosaicFrameSr(const imaging::RawSnapshot& rgb, std::uint32_t cfa) {
    auto out = std::make_shared<imaging::RawSnapshot>();
    out->requestId = rgb.requestId;
    out->timestampNs = rgb.timestampNs;
    out->width = rgb.width;
    out->height = rgb.height;
    out->packedRowStrideBytes = rgb.width * 2;
    out->sourceRowStrideBytes = std::int32_t(rgb.width * 2);
    out->sourcePixelStrideBytes = 2;
    out->metadata = rgb.metadata;
    out->colorState = rgb.colorState;
    out->raw16.resize(std::size_t(rgb.width) * rgb.height * 2);
    const auto colours = geometry::cfaColorIndices(cfa);
    for (std::uint32_t y = 0; y < rgb.height; ++y) {
        const auto* from = rgb.raw16.data() + std::size_t(y) * rgb.packedRowStrideBytes;
        auto* to = out->raw16.data() + std::size_t(y) * out->packedRowStrideBytes;
        for (std::uint32_t x = 0; x < rgb.width; ++x)
            std::memcpy(to + 2 * x, from + 6 * x + 2 * colours[2 * (y & 1) + (x & 1)], 2);
    }
    return out;
}

}  // namespace rawrcam::capture::multiframe

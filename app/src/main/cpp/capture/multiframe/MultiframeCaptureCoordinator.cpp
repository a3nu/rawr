#include "capture/multiframe/MultiframeCaptureCoordinator.h"

#include <android/log.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "capture/CaptureRequest.h"
#include "capture/multiframe/LadderPlan.h"
#include "capture/multiframe/MergeExposure.h"
#include "diagnostics/logging/RuntimeTraceRecorder.h"
#include "imaging/FrameLimits.h"
#include "develop/HotPixelCalibration.h"
#include "vulkan/VulkanContext.h"
namespace rawrcam::capture::multiframe {
namespace {
constexpr const char* kTag = "RawrCamNative";
constexpr std::size_t kMultiframeCaptureFrames = 30u;
// A copied RAW slot becomes snapshot-ready only when its preview fence retires.
// Keep one slot of headroom per in-flight preview frame so shutter capture can
// obtain 30 ready frames without waiting on or starving the realtime pipeline.
constexpr std::size_t kMultiframeRingFrames = kMultiframeCaptureFrames + rawrcam::imaging::kRealtimeFramesInFlight;
// Extra ring slots while the ladder capture is on: its frames plus two for the preview.
constexpr std::size_t kLadderRingSlots = kMaxLadderFrames + 2u;
// The ring is uncompressed RAW16 on the GPU. Its byte budget is the footprint
// tuned on a 12.5 MP sensor; larger sensors get fewer frames, never more memory.
constexpr std::uint64_t kMultiframeRingByteBudget =
    static_cast<std::uint64_t>(kMultiframeRingFrames) * 4096u * 3072u * sizeof(uint16_t);
std::size_t multiframeRingFrames(uint32_t width, uint32_t height) {
    const std::uint64_t frameBytes = static_cast<std::uint64_t>(width) * height * sizeof(uint16_t);
    const std::size_t minimum = 2u + rawrcam::imaging::kRealtimeFramesInFlight;
    if (frameBytes == 0) return minimum;
    return std::clamp<std::size_t>(static_cast<std::size_t>(kMultiframeRingByteBudget / frameBytes), minimum,
                                   kMultiframeRingFrames);
}

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, kTag, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, kTag, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, kTag, __VA_ARGS__)
}  // namespace
MultiframeCaptureCoordinator::MultiframeCaptureCoordinator(vulkan::VulkanContext& context, std::mutex& queueMutex,
                                                           std::string filesDir, PostGain postGain)
    : vulkanContext_(context),
      postGainFor_(std::move(postGain)),
      mfsrService_(std::make_unique<MfsrCaptureService>(context, queueMutex, std::move(filesDir))) {}
MultiframeCaptureCoordinator::~MultiframeCaptureCoordinator() { shutdown(); }

bool MultiframeCaptureCoordinator::skipWhileCollecting(std::uint64_t timestampNs) noexcept {
    if (!collecting_ || collectSpacingNs_ == 0u) return false;
    if (collectedNs_ != 0u && timestampNs < collectedNs_ + collectSpacingNs_) return true;
    collectedNs_ = timestampNs;
    return false;
}

void MultiframeCaptureCoordinator::recordFrame(VkCommandBuffer command, VkImage rawCopy, uint64_t timestampNs,
                                               const metadata::FrameMetadataSnapshot& metadata,
                                               const color::FrameColorTransform& color) {
    if (multiframeFrameRing_ && !skipWhileCollecting(timestampNs))
        multiframeFrameRing_->observeSubmit(command, rawCopy, timestampNs, metadata, color);
}
void MultiframeCaptureCoordinator::recordFrameFromBuffer(VkCommandBuffer command, VkBuffer rawBuffer,
                                                         uint32_t rowLengthPixels, uint64_t timestampNs,
                                                         const metadata::FrameMetadataSnapshot& metadata,
                                                         const color::FrameColorTransform& color) {
    if (multiframeFrameRing_ && !skipWhileCollecting(timestampNs))
        multiframeFrameRing_->observeSubmitFromBuffer(command, rawBuffer, rowLengthPixels, timestampNs, metadata, color);
}
void MultiframeCaptureCoordinator::configureFullSize(uint32_t width, uint32_t height, uint32_t cfa) {
    config_ = {width, height, cfa};
    configured_ = true;
    fullSizeOnly_ = true;
    resetZsl();
    // The service skips the warm arena when its layout would be several GiB:
    // a 50 MP frame needs ~3.1 GiB (HDR+ Quality) to ~3.4 GiB (Rexture)
    // before any input frame, and the system kills the app shortly after the
    // camera opens. Small (12.5 MP) geometries still warm as before.
    mfsrService_->configure(config_, experimentalMultiframeEnabled_);
}
void MultiframeCaptureCoordinator::configure(uint32_t width, uint32_t height, uint32_t cfa) {
    config_ = {width, height, cfa};
    configured_ = true;
    fullSizeOnly_ = fullSizeExpected_;
    resetZsl();
    // A capture-stream route is sized by configureFullSize right after (a failed capture window fails the whole
    // camera start): the viewfinder-size ring (~0.8 GB at 12.5 MP) and warm arena would only be built to be torn down.
    if (fullSizeExpected_) return;
    initializeZslIfNeeded();
    mfsrService_->configure(config_, experimentalMultiframeEnabled_);
}
void MultiframeCaptureCoordinator::reset() noexcept {
    endCollection();
    abandonActiveBracket();
    if (mfsrService_) mfsrService_->reset();
    resetZsl();
    configured_ = false;
    fullSizeOnly_ = false;
    config_ = {};
}
void MultiframeCaptureCoordinator::shutdown() noexcept {
    reset();
    mfsrService_.reset();
}
void MultiframeCaptureCoordinator::setExperimentalMultiframeEnabled(bool enabled) noexcept {
    if (experimentalMultiframeEnabled_ == enabled) return;
    experimentalMultiframeEnabled_ = enabled;
    // Live multiframe owns an uncompressed RAW16 GPU ring. RZSL persistence is a
    // separate opt-in compressed path and does not keep the RAW ring alive.
    resetZsl();
    if (experimentalMultiframeEnabled_) initializeZslIfNeeded();
}

void MultiframeCaptureCoordinator::setPersistZslRingEnabled(bool enabled) noexcept {
    if (persistZslRingEnabled_ == enabled) return;
    persistZslRingEnabled_ = enabled;
    rawrcam::diagnostics::RuntimeTraceRecorder::instance().record(rawrcam::diagnostics::RuntimeTraceStage::ZslRingState,
                                                                  0, 0, -1, 0, 0, enabled ? 1u : 0u, 0);
}

void MultiframeCaptureCoordinator::initializeZslIfNeeded() noexcept {
    if (!configured_ || fullSizeOnly_) return;
    try {
        if (liveRawRingNeeded() && !multiframeFrameRing_) {
            // The ladder capture pins its frames next to a full normal burst.
            const std::size_t normalCapacity = multiframeRingFrames(config_.rawWidth, config_.rawHeight);
            const std::size_t calibrationCapacity = develop::calibration::kRequestedFrames +
                rawrcam::imaging::kRealtimeFramesInFlight + 1u;
            const std::size_t ringFrames = experimentalMultiframeEnabled_
                ? normalCapacity + (rextureBracketEnabled_ ? kLadderRingSlots : 0u)
                : std::min(normalCapacity, calibrationCapacity);
            multiframeFrameRing_ = std::make_unique<rawrcam::capture::multiframe::MultiframeFrameRing>(
                vulkanContext_.physicalDevice(), vulkanContext_.device(), config_.rawWidth, config_.rawHeight,
                ringFrames);
            ringCapacity_ = ringFrames;
            rawrcam::diagnostics::RuntimeTraceRecorder::instance().record(
                rawrcam::diagnostics::RuntimeTraceStage::ZslRingReady, 0, 0, -1, 0, 0,
                static_cast<uint32_t>(ringFrames), static_cast<int64_t>(multiframeFrameRing_->usedBytes()));
        }
    } catch (...) {
        multiframeFrameRing_.reset();
        rawrcam::diagnostics::RuntimeTraceRecorder::instance().record(
            rawrcam::diagnostics::RuntimeTraceStage::ZslRingRetireFail, 0, 0, -1, 0, 0, 1u, 0);
    }
}

bool MultiframeCaptureCoordinator::beginCalibrationCollection() noexcept {
    if (!configured_ || calibrationCollecting_ || pendingMultiframeCapture_ || activeBracket_) return false;
    calibrationCollecting_ = true;
    initializeZslIfNeeded();
    if (!fullSizeOnly_ && !multiframeFrameRing_) {
        calibrationCollecting_ = false;
        return false;
    }
    calibrationAfterNs_ = multiframeFrameRing_ ? multiframeFrameRing_->latestInputTimestampNs() : 0u;
    return true;
}

void MultiframeCaptureCoordinator::endCalibrationCollection() noexcept {
    if (!calibrationCollecting_) return;
    calibrationCollecting_ = false;
    calibrationAfterNs_ = 0;
    cancelPreparedMultiframeCapture();
    // Snapshot pins own their RAW ring until the measurement worker releases them.
    // Never tear down a ring which the normal multiframe setting owns.
    if (!experimentalMultiframeEnabled_) {
        multiframeFrameRing_.reset();
        ringCapacity_ = 0;
    }
}

uint32_t MultiframeCaptureCoordinator::prepareCalibrationFrames(bool allowPartial) noexcept {
    if (!calibrationCollecting_ || !multiframeFrameRing_ || pendingMultiframeCapture_) return 0u;
    return freezePreparedFrames(develop::calibration::kRequestedFrames, 0u, calibrationAfterNs_,
        allowPartial ? develop::calibration::kMinFrames : develop::calibration::kRequestedFrames);
}

void MultiframeCaptureCoordinator::retireFrame(uint64_t timestampNs) noexcept {
    if (!multiframeFrameRing_) return;
    const auto frameId = multiframeFrameRing_->markReadyForTimestamp(timestampNs);
    if (!frameId || !activeBracket_) return;
    const auto* metadata = multiframeFrameRing_->metadataFor(*frameId);
    if (!metadata || !metadata->optimizedStillRequestId ||
        *metadata->optimizedStillRequestId != activeBracket_->requestId())
        return;
    try {
        auto frame = multiframeFrameRing_->freezeFrame(*frameId);
        const bool accepted = frame && activeBracket_->offer(std::move(*frame));
        LOGI("MULTIFRAME_BRACKET_FRAME request=%llu accepted=%d exposureNs=%lld iso=%d",
             static_cast<unsigned long long>(activeBracket_->requestId()), accepted ? 1 : 0,
             static_cast<long long>(metadata->exposureTimeNs), metadata->sensitivity);
        // A frame that could not be pinned must not close the collector for later frames.
        if ((frame && !accepted) || activeBracket_->full()) activeBracket_.reset();
    } catch (const std::exception& e) {
        LOGE("MULTIFRAME_BRACKET_FRAME_FAIL %s", e.what());
    }
}

void MultiframeCaptureCoordinator::abandonActiveBracket() noexcept {
    if (activeBracket_) activeBracket_->abandon();
    activeBracket_.reset();
}

void MultiframeCaptureCoordinator::abandonBracket(std::uint64_t bracketRequestId) noexcept {
    if (activeBracket_ && activeBracket_->requestId() == bracketRequestId) abandonActiveBracket();
}

std::shared_ptr<BracketCollector> MultiframeCaptureCoordinator::armLongExposureBurst(std::uint32_t maxFrames, bool calibration) noexcept {
    if ((calibration ? !calibrationCollecting_ : (!experimentalMultiframeEnabled_ || calibrationCollecting_)) || !multiframeFrameRing_ || pendingMultiframeCapture_ || config_.cfa > 3u)
        return nullptr;
    // Pinned long frames share the ring with the preview frames in flight.
    const std::size_t capacity = calibration ? ringCapacity_ : multiframeRingFrames(config_.rawWidth, config_.rawHeight);
    const std::size_t free = capacity > rawrcam::imaging::kRealtimeFramesInFlight + 1u
                                 ? capacity - rawrcam::imaging::kRealtimeFramesInFlight - 1u
                                 : 0u;
    const auto frames = static_cast<std::uint32_t>(std::min<std::size_t>(maxFrames, free));
    if (frames < 2u) {
        LOGW("MULTIFRAME_LONG_BURST_SKIP freeSlots=%zu", free);
        return nullptr;
    }
    try {
        abandonActiveBracket();
        bracketHold_->opened.fetch_add(1, std::memory_order_acq_rel);
        activeBracket_ = std::make_shared<BracketCollector>(
            nextBracketRequestId_++, frames,
            [hold = bracketHold_] { hold->done.fetch_add(1, std::memory_order_acq_rel); });
        LOGI("MULTIFRAME_LONG_BURST_ARMED request=%llu frames=%u",
             static_cast<unsigned long long>(activeBracket_->requestId()), frames);
        return activeBracket_;
    } catch (...) {
        activeBracket_.reset();
        return nullptr;
    }
}

uint32_t MultiframeCaptureCoordinator::prepareExperimentalMultiframeOnShutter(uint32_t maxFrames,
                                                                               std::uint64_t beforeNs) noexcept {
    auto& trace = rawrcam::diagnostics::RuntimeTraceRecorder::instance();
    if (!experimentalMultiframeEnabled_ || calibrationCollecting_ || !multiframeFrameRing_ || pendingMultiframeCapture_) {
        trace.record(rawrcam::diagnostics::RuntimeTraceStage::MultiframeTrigger, 0, 0, -1, 0, 0, 1u, 0);
        return 0u;
    }
    return freezePreparedFrames(maxFrames, beforeNs, 0u, 2u);
}

uint32_t MultiframeCaptureCoordinator::adoptFrozen(std::optional<FrozenBurst> frozen, uint32_t minimum) {
    auto& trace = rawrcam::diagnostics::RuntimeTraceRecorder::instance();
    trace.record(rawrcam::diagnostics::RuntimeTraceStage::MultiframeSnapshot, 0, 0, -1, 0, 0,
                 static_cast<uint32_t>(frozen ? frozen->refs.size() : 0),
                 static_cast<int64_t>(multiframeFrameRing_->usedBytes()));
    if (!frozen || frozen->frames.size() < minimum) {
        trace.record(rawrcam::diagnostics::RuntimeTraceStage::MultiframeFail, 0, 0, -1, 0, 0, 4u, 0);
        return 0u;
    }
    auto pending = std::make_unique<rawrcam::capture::multiframe::PendingMultiframeCapture>();
    pending->snapshot = std::move(frozen->snapshot);
    pending->refs = std::move(frozen->refs);
    pending->frames = std::move(frozen->frames);
    pending->metadata = std::move(frozen->metadata);
    pending->colors = std::move(frozen->colors);
    pending->referenceIndex = frozen->referenceIndex;
    pending->quadMerge = frozen->quadMerge;
    pending->referenceMetadata = frozen->referenceMetadata;
    pending->referenceColor = frozen->referenceColor;
    const uint32_t frameCount = static_cast<uint32_t>(pending->frames.size());
    const std::uint64_t referenceId = pending->refs[pending->referenceIndex].frameId;
    pendingMultiframeCapture_ = std::move(pending);
    pendingFromBefore_ = false;
    trace.record(rawrcam::diagnostics::RuntimeTraceStage::MultiframeTrigger, 0, referenceId, -1, 0, 0, 0u,
                 frameCount);
    return frameCount;
}

std::uint64_t MultiframeCaptureCoordinator::beginCollection(std::uint64_t spacingNs) noexcept {
    if (!experimentalMultiframeEnabled_ || calibrationCollecting_ || collecting_ || !multiframeFrameRing_ ||
        pendingMultiframeCapture_ || config_.cfa > 3u)
        return 0u;
    const auto newest = multiframeFrameRing_->latestInputTimestampNs();
    if (newest == 0u) return 0u;
    collecting_ = true;
    collectSpacingNs_ = spacingNs;
    collectedNs_ = 0;
    bracketHold_->opened.fetch_add(1, std::memory_order_acq_rel);
    return newest;
}

std::vector<metadata::FrameMetadataSnapshot> MultiframeCaptureCoordinator::collectedFrames(
    std::uint64_t afterNs) const noexcept {
    try {
        if (collecting_ && multiframeFrameRing_) return multiframeFrameRing_->framesAfter(afterNs);
    } catch (const std::exception& e) {
        LOGW("MULTIFRAME_COLLECT_LIST_FAIL %s", e.what());
    }
    return {};
}

std::uint32_t MultiframeCaptureCoordinator::prepareCollectedFrames(
    const std::vector<std::uint64_t>& timestampsNs) noexcept {
    if (!collecting_) return 0u;
    endCollection();
    try {
        if (multiframeFrameRing_ && !pendingMultiframeCapture_)
            return adoptFrozen(multiframeFrameRing_->freezeFrames(timestampsNs), 2u);
    } catch (const std::exception& e) {
        pendingMultiframeCapture_.reset();
        LOGE("MULTIFRAME_COLLECT_PREPARE_FAIL %s", e.what());
    }
    return 0u;
}

void MultiframeCaptureCoordinator::endCollection() noexcept {
    if (!collecting_) return;
    collecting_ = false;
    bracketHold_->done.fetch_add(1, std::memory_order_acq_rel);
}

uint32_t MultiframeCaptureCoordinator::freezePreparedFrames(uint32_t maxFrames, std::uint64_t beforeNs,
                                                            std::uint64_t afterNs, uint32_t minimum) noexcept {
    auto& trace = rawrcam::diagnostics::RuntimeTraceRecorder::instance();
    // The merge handles every 2x2 Bayer arrangement (codes 0..3); anything else
    // (e.g. MONO) has no CFA phases to merge, so say why instead of going quiet.
    if (config_.cfa > 3u) {
        trace.record(rawrcam::diagnostics::RuntimeTraceStage::MultiframeFail, 0, 0, -1, 0, 0, 5u, config_.cfa);
        LOGW("MULTIFRAME_UNAVAILABLE reason=cfa code=%u", config_.cfa);
        return 0u;
    }
    try {
        const auto frames = adoptFrozen(multiframeFrameRing_->freeze(maxFrames, beforeNs, afterNs), minimum);
        pendingFromBefore_ = frames != 0u && afterNs == 0u;
        return frames;
    } catch (const std::exception& e) {
        pendingMultiframeCapture_.reset();
        LOGE("MULTIFRAME_GPU_PREPARE_FAIL %s", e.what());
        return 0u;
    } catch (...) {
        pendingMultiframeCapture_.reset();
        LOGE("MULTIFRAME_GPU_PREPARE_FAIL unknown exception");
        return 0u;
    }
}

void MultiframeCaptureCoordinator::cancelPreparedMultiframeCapture() noexcept {
    endCollection();
    abandonActiveBracket();
    pendingMultiframeCapture_.reset();
}
bool MultiframeCaptureCoordinator::adoptPreparedCapture(std::unique_ptr<PendingMultiframeCapture> capture) noexcept {
    if (!capture || capture->frames.size() < 2 || pendingMultiframeCapture_) return false;
    pendingMultiframeCapture_ = std::move(capture);
    pendingFromBefore_ = false;
    return true;
}

std::string MultiframeCaptureCoordinator::pollMultiframeDngCompletion() { return mfsrService_->pollDngCompletion(); }

std::string MultiframeCaptureCoordinator::pollMultiframeJpegCompletion() { return mfsrService_->pollJpegCompletion(); }

uint64_t MultiframeCaptureCoordinator::startPreparedMultiframeCapture(
    rawrcam::encoding::dng::DngCaptureContext baseDng, rawrcam::encoding::dng::DngCaptureContext mergedDng,
    rawrcam::capture::JpegCaptureRequest mergedJpeg, bool dumpRzslRequested,
    rawrcam::capture::multiframe::MultiframeTuning tuning,
    rawrcam::capture::multiframe::MultiframeBaseFrameMode baseFrameMode, const tonemap::TonemapParams& tone,
    bool filmEnabled, const spektrafilm_native::FilmLook& filmLook) noexcept {
    // A rejected request closes its destinations as the contexts go out of scope.
    const bool jpegRequested = mergedJpeg.output.outputFd.valid();
    const bool calibrationOnly = !mergedJpeg.hotPixelCalibrationNonce.empty();
    const bool hasOutput = baseDng.outputFd.valid() || mergedDng.outputFd.valid() || jpegRequested;
    // A prepared calibration burst cannot be consumed by an ordinary save,
    // and an ordinary prepared burst cannot be consumed by calibration.
    if (calibrationOnly != calibrationCollecting_) return 0u;
    if (calibrationOnly && (!develop::calibration::isArmed(mergedJpeg.hotPixelCalibrationNonce) ||
        preparedFrameCount() < develop::calibration::kMinFrames ||
        preparedFrameCount() > develop::calibration::kRequestedFrames)) return 0u;
    if (!pendingMultiframeCapture_ || !validMultiframeOutputIntent(calibrationOnly, hasOutput, dumpRzslRequested) ||
        (jpegRequested && (mergedJpeg.output.quality < 95 || mergedJpeg.output.quality > 100))) {
        pendingMultiframeCapture_.reset();
        return 0u;
    }

    // Admission must never throw out of this noexcept entry point: a failure
    // rejects the capture, and the contexts close their outputs on unwinding.
    try {
        auto frozenTonemap = baseDng.captureTone ? *baseDng.captureTone : tone;
        frozenTonemap.aePostGain = postGainFor_(pendingMultiframeCapture_->referenceMetadata);
        // AE OFF bursts (rawr auto exposure; Manual's gain is 1x): the frozen
        // gain is the app's digital gain past analog ISO plus the smoothed
        // target residual. RAW samples stay unscaled; DNGs carry it.
        if (pendingMultiframeCapture_->referenceMetadata.aeMode == 0 && frozenTonemap.aePostGain > 0.0f) {
            const float gainEv = std::log2(frozenTonemap.aePostGain);
            if (std::abs(gainEv) > 1.0e-3f) {
                mergedDng.baselineExposureEV = mergedDng.baselineExposureEV.value_or(0.0f) + gainEv;
                baseDng.baselineExposureEV = baseDng.baselineExposureEV.value_or(0.0f) + gainEv;
            }
        }
        abandonActiveBracket();
        // The ring's quad samples were kept for MFSR, and only it reads them as they are: a switch to another merge a
        // moment before the press does not lose the photo.
        if (pendingMultiframeCapture_->quadMerge && pendingMultiframeCapture_->referenceMetadata.quadSamples)
            tuning.mfsr = 1u;
        // MFSR's photo is the moment of the press: of frames from before it, the newest is the reference, not the middle
        // one. The phone may still have been moving then.
        if (auto& p = *pendingMultiframeCapture_; tuning.mfsr && pendingFromBefore_ && !p.metadata.empty()) {
            p.referenceIndex = std::uint32_t(p.metadata.size() - 1);
            p.referenceMetadata = p.metadata.back();
            if (p.colors.size() == p.metadata.size()) p.referenceColor = p.colors.back();
        }
        const bool captureFilmEnabled = baseDng.captureFilm ? baseDng.captureFilmEnabled : filmEnabled;
        const auto captureFilm = baseDng.captureFilm ? *baseDng.captureFilm : filmLook;
        auto capture = std::move(pendingMultiframeCapture_);
        const uint64_t requestId =
            mfsrService_->start(std::move(capture), std::move(baseDng), std::move(mergedDng), std::move(mergedJpeg),
                                dumpRzslRequested, frozenTonemap, tuning, baseFrameMode, captureFilmEnabled, captureFilm);
        if (requestId == 0u) {
            // The service owned and closed the outputs on rejection; nothing pending remains.
            return 0u;
        }
        return requestId;
    } catch (const std::exception& e) {
        LOGW("MULTIFRAME_START_REJECTED %s", e.what());
    } catch (...) {
        LOGW("MULTIFRAME_START_REJECTED unknown");
    }
    pendingMultiframeCapture_.reset();
    return 0u;
}

void MultiframeCaptureCoordinator::resetZsl() noexcept {
    calibrationCollecting_ = false;
    calibrationAfterNs_ = 0;
    cancelPreparedMultiframeCapture();
    // Ring destruction waits its GPU copy fences before codec source buffers disappear.
    multiframeFrameRing_.reset();
}

void MultiframeCaptureCoordinator::commitFrame(uint64_t timestampNs) noexcept {
    if (multiframeFrameRing_) multiframeFrameRing_->commitTimestamp(timestampNs);
}
void MultiframeCaptureCoordinator::discardFrame(uint64_t timestampNs) noexcept {
    if (multiframeFrameRing_) multiframeFrameRing_->discardTimestamp(timestampNs);
}

void MultiframeCaptureCoordinator::setRextureBracketEnabled(bool enabled) noexcept {
    if (rextureBracketEnabled_ == enabled) return;
    rextureBracketEnabled_ = enabled;
    // The ring is sized when it is built.
    if (!experimentalMultiframeEnabled_) return;
    resetZsl();
    initializeZslIfNeeded();
}

std::uint32_t MultiframeCaptureCoordinator::preparedBracketFrameCount() const noexcept {
    const auto* burst = pendingMultiframeCapture_.get();
    return burst && burst->ladder ? static_cast<std::uint32_t>(burst->ladder->frames.size()) : 0u;
}

std::uint32_t MultiframeCaptureCoordinator::dropPreparedOffExposure(double toleranceEv) noexcept {
    auto* burst = pendingMultiframeCapture_.get();
    if (!burst || !burst->snapshot || burst->frames.empty()) return preparedFrameCount();
    const double newest = linearExposure(burst->metadata.back());
    if (!(newest > 0.0)) return preparedFrameCount();
    const bool newestIsReference = burst->referenceIndex + 1u == burst->frames.size();
    for (std::size_t i = 0; i < burst->frames.size() && burst->frames.size() > 2u;) {
        const double exposure = linearExposure(burst->metadata[i]);
        if (exposure > 0.0 && std::abs(std::log2(exposure / newest)) <= toleranceEv) {
            ++i;
            continue;
        }
        burst->snapshot->release(burst->refs[i].frameId);
        burst->refs.erase(burst->refs.begin() + i);
        burst->frames.erase(burst->frames.begin() + i);
        burst->metadata.erase(burst->metadata.begin() + i);
        burst->colors.erase(burst->colors.begin() + i);
    }
    burst->referenceIndex =
        static_cast<std::uint32_t>(newestIsReference ? burst->frames.size() - 1u : burst->frames.size() / 2u);
    burst->referenceMetadata = burst->metadata[burst->referenceIndex];
    burst->referenceColor = burst->colors[burst->referenceIndex];
    return preparedFrameCount();
}

std::uint32_t MultiframeCaptureCoordinator::ladderFreeSlots(std::uint32_t normalLimit) const noexcept {
    if (!multiframeFrameRing_) return 0u;
    // The ladder is requested before the normal burst is frozen, so this reserves what that freeze will pin.
    constexpr std::size_t inFlight = rawrcam::imaging::kRealtimeFramesInFlight;
    const auto baseFrames = multiframeRingFrames(config_.rawWidth, config_.rawHeight);
    const auto normal = std::min<std::size_t>(std::clamp<std::size_t>(normalLimit, 2u, kMultiframeCaptureFrames),
                                              baseFrames - inFlight);
    const auto reserved = normal + inFlight;
    return ringCapacity_ > reserved ? static_cast<std::uint32_t>(ringCapacity_ - reserved) : 0u;
}

std::optional<metadata::FrameMetadataSnapshot> MultiframeCaptureCoordinator::newestRingMetadata() noexcept {
    if (!multiframeFrameRing_) return std::nullopt;
    try {
        auto peek = multiframeFrameRing_->freeze(2u);
        if (!peek || peek->metadata.empty()) return std::nullopt;
        return peek->metadata.back();
    } catch (...) {
        return std::nullopt;
    }
}

std::vector<std::uint64_t> MultiframeCaptureCoordinator::preparedTimestampsNs() const {
    std::vector<std::uint64_t> out;
    if (!pendingMultiframeCapture_) return out;
    for (const auto& ref : pendingMultiframeCapture_->refs) out.push_back(ref.timestampNs);
    return out;
}

std::shared_ptr<BracketCollector> MultiframeCaptureCoordinator::armLadderFrames(std::uint32_t count) noexcept {
    if (!experimentalMultiframeEnabled_ || config_.cfa > 3u || pendingMultiframeCapture_ || !multiframeFrameRing_ ||
        count == 0u || count > ringCapacity_)
        return nullptr;
    try {
        abandonActiveBracket();
        activeBracket_ = std::make_shared<BracketCollector>(
            nextBracketRequestId_++, count, [hold = bracketHold_] { hold->done.fetch_add(1, std::memory_order_acq_rel); });
        bracketHold_->opened.fetch_add(1, std::memory_order_acq_rel);
        return activeBracket_;
    } catch (...) {
        return nullptr;
    }
}

std::uint32_t MultiframeCaptureCoordinator::attachLadderFrames(std::vector<FrozenBurst> frames,
                                                               const std::vector<LadderFrame>& plan,
                                                               double captureMs) noexcept {
    auto* burst = pendingMultiframeCapture_.get();
    if (!burst || burst->frames.empty()) return 0u;
    try {
        auto ladder = std::make_shared<LadderFrames>();
        ladder->plan = plan;
        ladder->captureMs = captureMs;
        for (auto& f : frames) {
            if (f.frames.size() != 1u || f.metadata.size() != 1u || !f.snapshot || f.refs.size() != 1u ||
                f.refs.front().width != burst->refs.front().width || f.refs.front().height != burst->refs.front().height)
                continue;
            ladder->pins.push_back(std::move(f.snapshot));
            ladder->frames.push_back(f.frames.front());
            ladder->metadata.push_back(std::move(f.metadata.front()));
        }
        const auto count = static_cast<std::uint32_t>(ladder->frames.size());
        if (count != 0u) burst->ladder = std::move(ladder);
        return count;
    } catch (...) {
        return 0u;
    }
}
}  // namespace rawrcam::capture::multiframe

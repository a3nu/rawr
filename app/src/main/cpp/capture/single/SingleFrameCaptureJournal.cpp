#include "capture/single/SingleFrameCaptureJournal.h"

#include <utility>
#include <android/log.h>
#include "capture/CalibratedCaptureDefects.h"

#include "capture/persistence/ProcessingRecipe.h"
#include "diagnostics/logging/RuntimeTraceRecorder.h"

namespace rawrcam::capture {
void SingleFrameCaptureJournal::setAdmission(persistence::CaptureReservation reservation, std::string path) {
    reservation_ = std::move(reservation);
    durablePath_ = std::move(path);
}
void SingleFrameCaptureJournal::freeze(const encoding::dng::DngCaptureContext& dng, const JpegCaptureRequest& jpeg,
                                       bool jpegRequested) {
    frozen_ = {};
    // Copies never carry the output descriptors (encoding::OutputFd).
    // Retain hot-pixel intent even for a DNG-only capture.
    frozen_.dng = dng;
    frozen_.jpegRequested = jpegRequested;
    frozen_.jpeg = jpeg;
}
void SingleFrameCaptureJournal::commit(SingleFrameSnapshot& deferred) {
    if (frozen_.dng.captureTone) {
        deferred.tonemapParams = *frozen_.dng.captureTone;
        deferred.tonemapParams.aePostGain = deferred.aePostGain;
    }
    if (frozen_.dng.captureFilm) {
        deferred.filmEnabled = frozen_.dng.captureFilmEnabled;
        deferred.filmLook = *frozen_.dng.captureFilm;
    }
    persistence::CaptureJob job;
    job.frame = std::move(*deferred.frame);
    frozen_.dng.resolvedRecipe = persistence::resolvedRecipe(deferred.tonemapParams, deferred.aePostGain,
                                                             deferred.filmEnabled, deferred.filmLook);
    job.dng = frozen_.dng;
    if (frozen_.jpeg.singleJpegHotPixelCorrection != develop::BayerDefectSensitivity::Off) {
        bool matched = false;
        try {
            if (frozen_.jpeg.calibrationMaps)
                matched = resolveCalibratedSites(frozen_.jpeg,
                    multiframe::calibrationMapForFrame(job.frame.metadata, job.frame.width, job.frame.height));
        } catch (...) { frozen_.jpeg.calibratedSites.clear(); frozen_.jpeg.calibrationMaps.reset(); }
        __android_log_print(ANDROID_LOG_INFO, "RawrCamNative",
            "HOT_PIXEL_MAP_MATCH requestId=%llu path=single matched=%d sites=%zu",
            static_cast<unsigned long long>(job.frame.requestId), matched ? 1 : 0, frozen_.jpeg.calibratedSites.size());
    }
    job.jpeg = frozen_.jpeg;
    job.jpegRequested = frozen_.jpegRequested;
    job.tone = deferred.tonemapParams;
    job.gain = deferred.aePostGain;
    job.filmEnabled = deferred.filmEnabled;
    job.film = deferred.filmLook;
    persistence::save(durablePath_, job);
    if (!keepRawResident_.load()) {
        // Waiting payloads leave RAM; the worker reloads them when their turn comes.
        job.frame.raw16.clear();
        job.frame.raw16.shrink_to_fit();
        reservation_.reset();
    }
    *deferred.frame = std::move(job.frame);
    diagnostics::RuntimeTraceRecorder::instance().record(diagnostics::RuntimeTraceStage::StillDurable,
                                                         deferred.frame->timestampNs, deferred.frame->requestId);
    emit("STILL_JOB_DURABLE path=" + durablePath_);
}
void SingleFrameCaptureJournal::reloadRaw(SingleFrameSnapshot& snapshot) const {
    if (snapshot.frame->raw16.empty()) {
        auto stored = persistence::load(durablePath_);
        snapshot.frame->raw16 = std::move(stored.frame.raw16);
    }
}
}  // namespace rawrcam::capture

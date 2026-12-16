// Exposure/focus/spot-AE controls (Camera2-owned).
#include <iomanip>
#include <sstream>

#include "camera/NativeCameraController.h"
#include "camera/CameraControlSerialization.h"
#include "diagnostics/logging/RuntimeTraceRecorder.h"
#include "session/SessionEngine.h"

namespace rawrcam::session {

void SessionEngine::setExposureMode(int mode) {
    if (!cameraControls_.controller()) return;
    // Camera2 S/I is capability-gated. Do not publish the semantic UI mode
    // until the native camera owner has actually accepted that mode. This
    // prevents an unsupported/rejected S or I tap from looking selected while
    // the repeating request remains ordinary Auto/Manual underneath.
    bool accepted = true;
    const auto cameraMode = mode == 1   ? rawrcam::camera::ExposureControlMode::Manual
                            : mode == 2 ? rawrcam::camera::ExposureControlMode::ShutterPriority
                            : mode == 3 ? rawrcam::camera::ExposureControlMode::IsoPriority
                                        : rawrcam::camera::ExposureControlMode::Auto;
    accepted = cameraControls_.controller()->setExposureMode(cameraMode);
    if (!accepted) return;

    {
        const auto tracedState = cameraControls_.controller()->controlState();
        rawrcam::diagnostics::RuntimeTraceRecorder::instance().record(
            rawrcam::diagnostics::RuntimeTraceStage::ExposureMode, 0, 0, -1, tracedState.requestedExposureTimeNs,
            tracedState.requestedSensitivity, static_cast<std::uint32_t>(mode),
            static_cast<std::int64_t>(tracedState.exposureMode), std::atoi(tracedState.capabilities.cameraId.c_str()));
    }
}
void SessionEngine::setFlashMode(int mode) {
    if (auto* controller = cameraControls_.controller()) controller->setFlashMode(mode);
}
void SessionEngine::setManualExposureTimeNs(int64_t value) {
    if (!cameraControls_.controller()) return;
    const auto exposureMode = cameraControls_.controller()->controlState().exposureMode;
    if (exposureMode == rawrcam::camera::ExposureControlMode::ShutterPriority ||
        exposureMode == rawrcam::camera::ExposureControlMode::Manual) {
        cameraControls_.controller()->setManualExposureTimeNs(value);
    }
}
void SessionEngine::setManualSensitivity(int32_t value) {
    if (!cameraControls_.controller()) return;
    const auto exposureMode = cameraControls_.controller()->controlState().exposureMode;
    if (exposureMode == rawrcam::camera::ExposureControlMode::IsoPriority ||
        exposureMode == rawrcam::camera::ExposureControlMode::Manual) {
        cameraControls_.controller()->setManualSensitivity(value);
    }
}
void SessionEngine::setExposureCompensationSteps(int32_t value) {
    if (!cameraControls_.controller()) return;
    if (cameraControls_.controller()->controlState().exposureMode == rawrcam::camera::ExposureControlMode::Manual) {
        return;
    }
    cameraControls_.controller()->setExposureCompensationSteps(value);
}
void SessionEngine::setFocusMode(int mode, float x, float y, uint64_t requestId, uint64_t geometryRevision) {
    if (!cameraControls_.controller()) return;
    rawrcam::camera::FocusControlMode m = rawrcam::camera::FocusControlMode::Continuous;
    if (mode == 1)
        m = rawrcam::camera::FocusControlMode::LockedAuto;
    else if (mode == 2)
        m = rawrcam::camera::FocusControlMode::Manual;
    auto* controller = cameraControls_.controller();
    if (m != rawrcam::camera::FocusControlMode::LockedAuto) {
        controller->setFocusMode(m, requestId);
        return;
    }
    // Explicitly changing to AF-Lock is an intentional focus command, unlike
    // switching OVF/EVF. Preserve an existing sensor anchor even if off-frame.
    const auto controls = controller->controlState();
    auto point = controls.tapAfActive && controls.tapAfSensorTarget ?
        std::optional<rawrcam::geometry::NormalizedPoint>{{(*controls.tapAfSensorTarget)[0], (*controls.tapAfSensorTarget)[1]}} :
        controlPointAtDisplay(x, y, controls, geometryRevision);
    if (!point) point = controlPointAtDisplay(.5f, .5f, controls, geometryRevision);
    if (!point) {
        controller->acknowledgeFocusRequest(requestId);
        return;
    }
    if (controller->setFocusMode(m, requestId))
        controller->focusAtSensorNormalized(point->x, point->y, requestId);
}
void SessionEngine::setManualFocusNormalized(float value, uint64_t requestId) {
    if (cameraControls_.controller()) cameraControls_.controller()->setManualFocusNormalized(value, requestId);
}
namespace {
// A display point on a mirrored/undistorted viewfinder -> where it sits on the sensor.
std::optional<rawrcam::geometry::NormalizedPoint> throughLensWarp(
    rawrcam::geometry::NormalizedPoint point, uint32_t mirror,
    const std::optional<rawrcam::geometry::LensDistortionModel>& warp) {
    const auto m = rawrcam::geometry::mirroredUv(mirror, point.x, point.y);
    point = {float(m[0]), float(m[1])};
    if (!warp) return point;
    const auto s = rawrcam::geometry::sourceUv(*warp, point.x, point.y);
    if (s[0] < 0.0 || s[0] > 1.0 || s[1] < 0.0 || s[1] > 1.0) return std::nullopt;
    return rawrcam::geometry::NormalizedPoint{float(s[0]), float(s[1])};
}
}  // namespace
std::optional<rawrcam::geometry::PublishedCompositionGeometry> SessionEngine::photoControlGeometry(
    uint64_t generation) const {
    // Renderer owns and invalidates the value on surface/stream changes.
    // No session mutex or mutable realtime fields are needed for telemetry.
    const auto accepted = swapchainRenderer_.acceptedPreviewGeometry();
    if (!accepted || !generation || accepted->generation != generation || !accepted->geometry.valid())
        return std::nullopt;
    return accepted;
}

std::optional<rawrcam::geometry::NormalizedPoint> SessionEngine::controlPointAtDisplay(
    float x, float y, const rawrcam::camera::CameraControlState& controls, uint64_t geometryRevision) {
    std::lock_guard<std::mutex> lock(mu_);
    if (!realtime_.configured() || !swapchainRenderer_.ready() ||
        controls.capabilities.generation != realtime_.generation()) return std::nullopt;
    if (!controls.videoMode) {
        const auto accepted = photoControlGeometry(controls.capabilities.generation);
        if (!rawrcam::geometry::matchesCompositionRevision(accepted, controls.capabilities.generation, geometryRevision))
            return std::nullopt;
        return accepted->geometry.displayToSensor({x, y});
    }
    if (geometryRevision != rawrcam::geometry::kVideoGeometryRevision) return std::nullopt;
    // Preserve the existing video-source mapping (including active recording).
    const int rotation = (realtime_.sensorOrientationDegrees() - realtime_.displayRotationDegrees() + 360) % 360;
    const auto point = rawrcam::geometry::displayToSource(x, y, realtime_.previewWidth(), realtime_.previewHeight(),
        swapchainRenderer_.extent().width, swapchainRenderer_.extent().height, rotation, previewVideoCropRectLocked());
    return point ? throughLensWarp(*point, swapchainRenderer_.presentedLensMirror(),
                                  swapchainRenderer_.presentedLensWarp()) : std::nullopt;
}

std::string SessionEngine::cameraControlSnapshot() {
    auto* controller = cameraControls_.controller();
    if (!controller) return "{}";
    // Read acknowledgment first: a snapshot must not report a new request ID
    // with older camera state if a setter completes concurrently.
    const auto spotRequestId = spotAeRequestId_.load(std::memory_order_acquire);
    const auto controls = controller->controlState();
    auto json = rawrcam::camera::serializeCameraControlState(controls);
    if (json.empty() || json.back() != '}') return json;
    json.pop_back();
    json += ",\"semanticExposureMode\":" + std::to_string(static_cast<int>(controls.exposureMode)) +
            ",\"spotAeRequestId\":" + std::to_string(spotRequestId);
    // Projection is read-only. Off-frame targets are null, while native sensor
    // anchors and active flags remain intact. Video retains its existing UI.
    if (!controls.videoMode) {
        const auto accepted = photoControlGeometry(controls.capabilities.generation);
        const auto geometry = accepted ? std::optional{accepted->geometry} : std::nullopt;
        std::ostringstream out;
        out << std::setprecision(9) << ",\"compositionTargetProjection\":true"
            << ",\"compositionGeometryRevision\":" << (accepted ? accepted->revision : 0)
            << ",\"compositionEvfAspect\":" << (geometry && geometry->compositionEvf ? geometry->fittedImageAspect() : 0.f);
        auto appendPoint = [&](const char* key, const std::optional<rawrcam::geometry::NormalizedPoint>& point) {
            out << ",\"" << key << "\":";
            if (point) out << '[' << point->x << ',' << point->y << ']';
            else out << "null";
        };
        appendPoint("tapAfDisplayTarget", rawrcam::geometry::projectCompositionAnchor(geometry,
            controls.tapAfActive ? controls.tapAfSensorTarget : std::nullopt));
        appendPoint("spotAeDisplayTarget", rawrcam::geometry::projectCompositionAnchor(geometry,
            controls.spotAeActive && controls.exposureMode == camera::ExposureControlMode::Auto ?
                controls.spotAeSensorTarget : std::nullopt));
        json += out.str();
    }
    return json + '}';
}

void SessionEngine::focusAtDisplay(float x, float y, uint64_t requestId, uint64_t geometryRevision) {
    auto* controller = cameraControls_.controller();
    if (!controller) return;
    const auto point = controlPointAtDisplay(x, y, controller->controlState(), geometryRevision);
    if (point) controller->focusAtSensorNormalized(point->x, point->y, requestId);
    else controller->acknowledgeFocusRequest(requestId);
}
void SessionEngine::refocusAtAnchor(uint64_t requestId) {
    auto* controller = cameraControls_.controller();
    if (!controller) return;
    const auto controls = controller->controlState();
    if (controls.tapAfActive && controls.tapAfSensorTarget) {
        const auto& anchor = *controls.tapAfSensorTarget;
        controller->focusAtSensorNormalized(anchor[0], anchor[1], requestId);
    } else {
        controller->acknowledgeFocusRequest(requestId);
    }
}
void SessionEngine::clearTapAf(uint64_t requestId) {
    if (!cameraControls_.controller()) return;
    cameraControls_.controller()->clearTapAf(requestId);
}
std::string SessionEngine::faceDetectionsDisplaySnapshot(uint64_t geometryRevision) {
    if (!cameraControls_.controller()) return "[]";
    const auto controls = cameraControls_.controller()->controlState();
    const auto& faces = controls.faceDetections;
    const bool faceAf = controls.focusMode == camera::FocusControlMode::Continuous && !controls.tapAfActive;
    if (faces.empty()) return "[]";
    if (!controls.videoMode) {
        const auto accepted = photoControlGeometry(controls.capabilities.generation);
        if (!rawrcam::geometry::matchesCompositionRevision(accepted, controls.capabilities.generation, geometryRevision))
            return "[]";
        const auto* geometry = &accepted->geometry;
        std::ostringstream out;
        out << std::fixed << std::setprecision(4) << '[';
        bool first = true;
        for (const auto& face : faces) {
            const auto rect = rawrcam::geometry::projectCompositionFace(*geometry, face.x, face.y, face.w, face.h);
            if (!rect) continue;
            if (!first) out << ',';
            first = false;
            const bool targeted = faceAf && face.afTarget;
            const auto eye = targeted && face.afEye ? geometry->sensorToDisplay({(*face.afEye)[0], (*face.afEye)[1]}) : std::nullopt;
            out << '[' << rect->x << ',' << rect->y << ',' << rect->w << ',' << rect->h << ',' << int(face.score)
                << ',' << (targeted ? 1 : 0) << ',' << (eye ? eye->x : -1.f) << ',' << (eye ? eye->y : -1.f) << ']';
        }
        out << ']';
        return out.str();
    }
    if (geometryRevision != rawrcam::geometry::kVideoGeometryRevision) return "[]";
    std::lock_guard<std::mutex> lock(mu_);
    if (!realtime_.configured() || !swapchainRenderer_.ready() ||
        controls.capabilities.generation != realtime_.generation()) return "[]";
    const int presentationRotation =
        (realtime_.sensorOrientationDegrees() - realtime_.displayRotationDegrees() + 360) % 360;
    const uint32_t srcW = realtime_.previewWidth();
    const uint32_t srcH = realtime_.previewHeight();
    const uint32_t dstW = swapchainRenderer_.extent().width;
    const uint32_t dstH = swapchainRenderer_.extent().height;
    std::ostringstream s;
    s << std::fixed << std::setprecision(4) << '[';
    bool first = true;
    const auto crop = previewVideoCropRectLocked();
    const auto warp = swapchainRenderer_.presentedLensWarp();
    const uint32_t mirror = swapchainRenderer_.presentedLensMirror();
    for (const auto& f : faces) {
        // Sensor corners -> the undistorted, mirrored viewfinder.
        auto corner = [&](float sx, float sy) {
            if (warp) {
                const auto c = rawrcam::geometry::correctedUv(*warp, sx, sy);
                sx = float(c[0]);
                sy = float(c[1]);
            }
            const auto m = rawrcam::geometry::mirroredUv(mirror, sx, sy);
            sx = float(m[0]);
            sy = float(m[1]);
            return rawrcam::geometry::sourceToDisplay(sx, sy, srcW, srcH, dstW, dstH, presentationRotation, crop);
        };
        const auto a = corner(f.x, f.y);
        const auto b = corner(f.x + f.w, f.y + f.h);
        if (!a || !b) continue;
        const float x = std::min(a->x, b->x);
        const float y = std::min(a->y, b->y);
        const float w = std::abs(b->x - a->x);
        const float h = std::abs(b->y - a->y);
        if (!first) s << ',';
        first = false;
        const bool targeted = faceAf && f.afTarget;
        const auto eye = targeted && f.afEye ? corner((*f.afEye)[0], (*f.afEye)[1]) : decltype(a){};
        s << '[' << x << ',' << y << ',' << w << ',' << h << ',' << static_cast<int>(f.score)
          << ',' << (targeted ? 1 : 0) << ',' << (eye ? eye->x : -1.0f) << ',' << (eye ? eye->y : -1.0f) << ']';
    }
    s << ']';
    return s.str();
}
void SessionEngine::pickWhiteBalanceDisplay(float x, float y, uint64_t geometryRevision) {
    const auto* controller = cameraControls_.controller();
    if (!controller) return;
    const auto point = controlPointAtDisplay(x, y, controller->controlState(), geometryRevision);
    if (!point) return;
    std::lock_guard<std::mutex> lock(wbPickMutex_);
    wbPickPending_ = true;
    wbPickX_ = point->x;
    wbPickY_ = point->y;
    wbPickFramesLeft_ = 30;  // ~1 s of metered frames to find enough unclipped samples
}

void SessionEngine::setSpotAeDisplay(bool active, float x, float y, uint64_t requestId, uint64_t geometryRevision) {
    auto* controller = cameraControls_.controller();
    if (controller) {
        if (!active) {
            controller->setSpotMeteringTargetSensorNormalized(false, .5f, .5f);
        } else {
            const auto point = controlPointAtDisplay(x, y, controller->controlState(), geometryRevision);
            if (point) controller->setSpotMeteringTargetSensorNormalized(true, point->x, point->y);
        }
    }
    // Rejected margin taps are acknowledged too, so optimistic UI state can
    // return to the accepted anchor without creating a new metering region.
    spotAeRequestId_.store(requestId, std::memory_order_release);
}

}  // namespace rawrcam::session

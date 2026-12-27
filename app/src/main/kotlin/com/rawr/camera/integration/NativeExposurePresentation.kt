package com.rawr.camera.integration

import com.rawr.camera.model.*

/** Applied readouts and optimistic held rail presentation from native state. */
internal object NativeExposurePresentation {
    /**
     * Default keeps its legacy fine-grid projection. A precise value explicitly
     * selected via a standard detent or MEM stays represented after switching back.
     */
    private fun nearestId(
        values: Map<String, Number>,
        capability: DiscreteExposureCapability,
        target: Long,
        step: ManualExposureStep,
        preferredId: String
    ): String? {
        if (values[preferredId]?.toLong() == target) return preferredId
        val fine = capability.manualChoices?.defaultIds?.takeIf { step == ManualExposureStep.Default }
        return values.entries.asSequence().filter { fine == null || it.key in fine }
            .minByOrNull { kotlin.math.abs(it.value.toLong() - target) }?.key
    }

    fun project(
        current: CaptureUiState,
        snapshot: NativeCameraUiSnapshot,
        projection: NativeExposureProjection,
        videoFpsChanged: Boolean
    ): CaptureUiState {
        // Applied/telemetry readouts stay in shutter speeds (1/N) in every
        // mode, including Video: the monitor mirrors the actual exposure.
        // The shutter control resolves through the candidate labels, so
        // it shows degrees in Video (see CompactExposureButton).
        // Long exposure pending: the viewfinder runs 1/5 s at raised ISO;
        // show what the capture will use instead.
        val deferred = snapshot.deferredCaptureExposureNs > 0L
        val shownExposureNs = if (deferred) snapshot.deferredCaptureExposureNs else snapshot.appliedExposureTimeNs
        val shownSensitivity =
            if (deferred && snapshot.deferredCaptureReportedSensitivity > 0) snapshot.deferredCaptureReportedSensitivity
            else snapshot.appliedSensitivity
        val applied =
            ExposureAppliedState(
                shutter =
                    shownExposureNs?.let {
                        AppliedExposureReadout(
                            ExposureFormat.formatShutterNs(it),
                            nearestId(projection.shutterValuesNs, projection.capabilities.shutter,
                                it, current.manualExposureStep, current.exposureControl.requestedShutterId),
                            appliedValue = it
                        )
                    },
                iso =
                    shownSensitivity?.let {
                        AppliedExposureReadout(
                            it.toString(),
                            nearestId(projection.isoValues, projection.capabilities.iso,
                                it.toLong(), current.manualExposureStep, current.exposureControl.requestedIsoId),
                            appliedValue = it.toLong()
                        )
                    },
                evOrMeter =
                    if (snapshot.exposureMode == 0) {
                        snapshot.appliedEvSteps?.let { steps ->
                            AppliedExposureReadout(
                                ExposureFormat.formatEv(steps * snapshot.evStep),
                                projection.evSteps.entries
                                    .firstOrNull {
                                        it.value ==
                                            steps
                                    }?.key
                            )
                        }
                    } else {
                        null
                    }
            )
        // S/I own one axis in application/Camera2 state. The native snapshot is
        // necessarily one or more frames behind a just-selected held value, so
        // feeding that stale Camera2 request back into Compose makes the rail
        // visibly jump/revert and can make priority control appear nonfunctional.
        // Keep held request selections stable while gestures await the
        // backend. Applied readouts remain CaptureResult truth above.
        val requestedShutterId =
            if (current.exposureControl.mode == ExposureMode.ShutterPriority ||
                (current.exposureControl.mode == ExposureMode.Manual && snapshot.semanticExposureMode in 1..2) ||
                videoFpsChanged) {
                current.exposureControl.requestedShutterId
            } else if (snapshot.requestedShutterAngleDegrees != null && snapshot.semanticExposureMode in 1..2) {
                projection.shutterAnglesDeg.entries.firstOrNull { it.value == snapshot.requestedShutterAngleDegrees }?.key
                    ?: current.exposureControl.requestedShutterId
            } else {
                nearestId(projection.shutterValuesNs, projection.capabilities.shutter,
                    snapshot.requestedExposureTimeNs, current.manualExposureStep, current.exposureControl.requestedShutterId)
                    ?: current.exposureControl.requestedShutterId
            }
        val requestedIsoId =
            if (current.exposureControl.mode == ExposureMode.IsoPriority) {
                current.exposureControl.requestedIsoId
            } else {
                nearestId(projection.isoValues, projection.capabilities.iso,
                    snapshot.requestedSensitivity.toLong(), current.manualExposureStep, current.exposureControl.requestedIsoId)
                    ?: current.exposureControl.requestedIsoId
            }
        val requestedEvId =
            projection.evSteps.entries
                .firstOrNull { it.value == snapshot.requestedEvSteps }
                ?.key
                ?: current.exposureControl.requestedEvId
        val longExposure = LongExposureUiState(
            deferredNs = snapshot.deferredCaptureExposureNs,
            activeNs = snapshot.longExposureNs,
            startMs = snapshot.longExposureStartMs,
            lastHonored = snapshot.lastLongExposureHonored,
            totalMs = snapshot.longExposureTotalMs
        )
        return current.copy(
            exposureApplied = applied,
            spotAe = if (snapshot.semanticExposureMode != 0) current.spotAe.copy(active = false) else current.spotAe,
            sensitivityBoost = snapshot.appliedPostRawSensitivityBoost,
            longExposure = longExposure,
            rawFps = snapshot.appliedRawFps,
            viewfinderFps = snapshot.measuredViewfinderFps,
            exposureControl = current.exposureControl.copy(
                mode = ExposureMode.entries.getOrElse(snapshot.semanticExposureMode) { ExposureMode.Auto },
                requestedShutterId = requestedShutterId,
                requestedIsoId = requestedIsoId,
                requestedEvId = requestedEvId
            )
        )
    }
}

package com.rawr.camera.integration

import com.rawr.camera.model.*

/** Native spot AE owns the accepted target; off-frame is not inactive. */
internal object NativeSpotAePresentation {
    fun project(current: SpotAeUiState, snapshot: NativeCameraUiSnapshot, latestRequestId: Long): SpotAeUiState {
        if (snapshot.semanticExposureMode != 0) return current.copy(active = false, status = TargetStatus.Hidden)
        if (snapshot.spotAeRequestId < latestRequestId) return current
        if (!snapshot.compositionTargetProjection) return current.copy(targetVisible = true)
        val point = snapshot.spotAeDisplayTarget
        return current.copy(
            active = snapshot.spotAeActive,
            target = point ?: current.target,
            targetVisible = snapshot.spotAeActive && point != null,
            status = if (!snapshot.spotAeActive) TargetStatus.Hidden
                else if (current.status == TargetStatus.Hidden) TargetStatus.Settling else current.status
        )
    }
}

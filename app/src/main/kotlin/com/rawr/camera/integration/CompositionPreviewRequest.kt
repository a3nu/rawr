package com.rawr.camera.integration

import com.rawr.camera.model.CaptureUiState
import com.rawr.camera.model.MfsrQuickState
import com.rawr.camera.model.compositionFraming
import com.rawr.camera.model.within
import com.rawr.camera.settings.model.CompositionCrop
import com.rawr.camera.settings.model.CompositionViewfinderMode

/** Photo preview only; deliberately independent of the still capture recipe. */
internal data class CompositionPreviewRequest(
    val enabled: Boolean = false, val aspectNum: Int = 0, val aspectDen: Int = 0, val factor100: Int = 100
)

internal fun compositionPreviewRequest(mode: CompositionViewfinderMode, state: CaptureUiState,
                                       config: CompositionCrop?, mfsr: MfsrQuickState? = null): CompositionPreviewRequest {
    if (mode != CompositionViewfinderMode.EVF) return CompositionPreviewRequest()
    val framing = state.compositionFraming(state.selectedLensId, config).within(mfsr?.factor100(state) ?: 100)
    if (!framing.isActive) return CompositionPreviewRequest()
    return CompositionPreviewRequest(true, framing.aspect.num, framing.aspect.den, framing.factor100)
}

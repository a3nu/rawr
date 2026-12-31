package com.rawr.camera.settings.architecture

import com.rawr.camera.settings.model.*

/** Edits owned by the multiframe settings feature. */
internal fun reduceMultiframeSettings(
    state: SettingsUiState, action: SettingsApplicationAction
): SettingsUiState = when (action) {
    is SetMultiframeRextureNativeRgb -> {
        state.withValues(state.values.copy(multiframeRextureNativeRgb = action.enabled))
    }
    is SetMultiframeRextureDetailRestore -> {
        state.withValues(state.values.copy(multiframeRextureDetailRestore = action.enabled))
    }
    is SetRextureNarrowSearch -> state.withValues(state.values.copy(rextureNarrowSearch = action.enabled))
    is SetRextureHalfPyramid -> state.withValues(state.values.copy(rextureHalfPyramid = action.enabled))
    is SetRextureFitMotionCheck -> state.withValues(state.values.copy(rextureFitMotionCheck = action.enabled))
    is SetMultiframeRextureGrain -> {
        state.withValues(state.values.copy(multiframeRextureGrain = action.value))
    }
    is SetMultiframeRextureBracket -> {
        state.withValues(state.values.copy(multiframeRextureBracket = action.enabled))
    }
    is SetMultiframeQuadMerge -> {
        state.withValues(state.values.copy(multiframeQuadMerge = action.enabled))
    }
    is SetMultiframeCpuAlign -> {
        state.withValues(state.values.copy(multiframeCpuAlign = action.value))
    }

    is SetMultiframeBaseFrameMode -> {
        state.withValues(state.values.copy(multiframeBaseFrameMode = action.value))
    }

    is SetMultiframeNumericValue -> {
        val spec = MultiframeSpecs.forParameter(action.parameter)
        if (!spec.accepts(action.value)) {
            state
        } else {
            val values = state.values
            state.withValues(
                values.copy(
                    multiframeTuning = values.multiframeTuning.withValue(action.parameter, action.value)
                )
            )
        }
    }

    is SetMultiframeMergeAlgorithm -> {
        val values = state.values
        state.withValues(values.copy(multiframeTuning = values.multiframeTuning.copy(mergeAlgorithm = action.value)))
    }
    is SetMfsr -> state.withValues(state.values.copy(mfsr = action.value.sanitized()))
    else -> error("Unsupported multiframe settings action: $action")
}

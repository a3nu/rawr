package com.rawr.camera.settings.architecture

import com.rawr.camera.settings.model.*

/** Edits owned by the capture settings feature. */
internal fun reduceCaptureSettings(
    state: SettingsUiState, action: SettingsApplicationAction
): SettingsUiState = when (action) {
    is SetSelfTimer -> {
        state.withValues(state.values.copy(selfTimer = action.value))
    }

    is SetLocationTagging -> {
        state.withValues(state.values.copy(locationTagging = action.enabled))
    }

    is SetOisPreference -> {
        if (state.capabilities.oisSupported) {
            state.withValues(state.values.copy(oisEnabledPreference = action.enabled)).withApplication(
                ois = SettingApplicationState(action.enabled, SettingApplicationStatus.Applied)
            )
        } else {
            state
        }
    }

    is SetAntiFlicker -> {
        state.withValues(state.values.copy(antiFlicker = action.value)).withApplication(
            antiFlicker = SettingApplicationState(action.value, SettingApplicationStatus.Applied)
        )
    }

    is SetManualExposureStep -> state.withValues(state.values.copy(manualExposureStep = action.value))

    is SetExposureStep -> {
        state.withValues(state.values.copy(exposureStep = action.value))
    }

    is SetHighlightProtection -> {
        state.withValues(state.values.copy(highlightProtection = action.value))
    }

    is SetAutoKeyExposure -> {
        state.withValues(
            if (action.video) state.values.copy(videoAutoKeyExposure = action.value)
            else state.values.copy(autoKeyExposure = action.value)
        )
    }

    is SetLocalTone -> {
        state.withValues(
            state.values.copy(
                photoToneMapping = action.mode ?: state.values.photoToneMapping,
                localToneShadowsEv = action.shadowsEv?.let(LocalToneLimits::shadowsEv) ?: state.values.localToneShadowsEv,
                localToneTuning = action.tuning?.sanitized() ?: state.values.localToneTuning
            )
        )
    }

    is SetControlSurfaceStyle -> {
        state.withValues(state.values.copy(controlSurfaceStyle = action.style))
    }

    is SetLensProfiles -> {
        state.withValues(state.values.copy(lensProfiles = action.lenses))
    }

    is SetCompositionViewfinderMode -> state.withValues(state.values.copy(compositionViewfinderMode = action.value))
    is SetCompositionAppearance -> state.withValues(state.values.copy(compositionAppearance = action.value.sanitized()))
    is SetRememberCompositionSelections -> state.withValues(state.values.copy(
        rememberCompositionSelections = action.enabled,
        lastCompositionSelections = if (action.enabled) state.values.lastCompositionSelections else emptyMap()
    ))
    is SetCompositionGridInside -> state.withValues(state.values.copy(compositionGridInside = action.enabled))

    is SetGridMode -> {
        state.withValues(state.values.copy(gridMode = action.value))
    }

    is SetViewfinderDivisor -> {
        state.withValues(state.values.copy(viewfinderDivisor = action.divisor.coerceIn(1, 4)))
    }
    is SetScreenBrightnessBoostEnabled -> state.withValues(state.values.copy(
        screenBrightnessBoost = state.values.screenBrightnessBoost.copy(enabled = action.enabled)
    ))
    is SetScreenBrightnessBoostPercent -> state.withValues(state.values.copy(
        screenBrightnessBoost = state.values.screenBrightnessBoost.copy(percent = action.percent).sanitized()
    ))
    is SetRememberScreenBrightnessBoost -> state.withValues(state.values.copy(
        screenBrightnessBoost = state.values.screenBrightnessBoost.copy(rememberOnRelaunch = action.enabled)
    ))
    is SetLevelMeter -> {
        state.withValues(state.values.copy(levelMeterEnabled = action.enabled))
    }
    is SetFnShortcut -> {
        if (action.slot == com.rawr.camera.model.ControlSlot.ShutterRightTop ||
            action.slot == com.rawr.camera.model.ControlSlot.ShutterRightBottom) {
            state.withValues(state.values.copy(
                controlArrangement = state.values.controlArrangement.assign(
                    com.rawr.camera.model.CaptureMode.Photo,
                    action.slot,
                    action.element
                )
            ))
        } else state
    }
    is SetLevelMeterStyle -> {
        state.withValues(state.values.copy(levelMeterStyle = action.value))
    }
    else -> error("Unsupported capture settings action: $action")
}

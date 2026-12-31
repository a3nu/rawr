package com.rawr.camera.settings.ui

import androidx.compose.foundation.layout.*
import androidx.compose.runtime.Composable
import com.rawr.camera.settings.architecture.*
import com.rawr.camera.settings.model.*

@Composable
internal fun MultiframeSettings(state: SettingsUiState, dispatch: SettingsDispatch) {
    val enabled = state.values.experimentalMultiframeEnabled
    val tuning = state.values.multiframeTuning
    val spec = { parameter: MultiframeNumericParameter -> MultiframeSpecs.forParameter(parameter) }
    val rexture = tuning.mergeAlgorithm == MultiframeMergeAlgorithm.Rexture
    SettingsPageContainer {
        SettingsGroup(
            description = "Multiframe still pipeline. Off leaves the existing single-frame capture path untouched."
        ) {
            SettingsSwitchRow(
                title = "Multiframe",
                checked = enabled
            ) { dispatch.invoke(SetExperimentalMultiframeEnabled(it)) }
        }
        SettingsGroup {
            SettingsSwitchRow(
                title = "Save Base DNG",
                checked = state.values.saveBaseDng,
                enabled = enabled && state.values.dngEnabled
            ) { dispatch.invoke(SetSaveBaseDng(it)) }
        }
        SettingsGroup(
            title = "Merge Algorithm",
            description = "Both merges use the sharpest frame of the last quarter second before the shutter as the base. " +
                "HDR+ Quality: per-frequency merge, cleaner with mild sharpening; a frame is left out of the tiles where it moved, so moving subjects stay sharp. " +
                "Rexture: kernel-regression merge of the whole burst at native resolution, aligned and weighted per pixel. Up to about 56 MP it merges the whole frame (JPEG and DNG); above that it merges in strips and saves DNG only. " +
                "(Native resolution only.) " +
                "MFSR (experimental): combines the burst's hand movement into real detail, without AI. With a 1.5× or 2× " +
                "frameline selected, the merged DNG and JPEG hold just that area at about full resolution; keep Save Base " +
                "DNG on to keep the whole frame, and turn on Crop JPEG to framelines when saving JPEGs. Without one it " +
                "merges the whole frame. Use 12 frames or more (2× needs at least 8), static subjects and a 12 MP class " +
                "lens. When it cannot be used, Rexture merges instead and the photo information says why."
        ) {
            MultiframeMergeAlgorithm.entries.forEachIndexed { index, candidate ->
                if (index > 0) SettingDivider()
                SettingsSelectionRow(
                    title = candidate.label,
                    selected = tuning.mergeAlgorithm == candidate,
                    enabled = enabled
                ) { dispatch.invoke(SetMultiframeMergeAlgorithm(candidate)) }
            }
        }
        SettingsGroup(
            title = "Output",
            description = "Double-tap any parameter label to restore its default."
        ) {
            MultiframeSlider(spec(MultiframeNumericParameter.MaxFrames), tuning, enabled, dispatch)
            SettingDivider()
            if (rexture) {
                SettingsSwitchRow(
                    title = "Rexture Native RGB",
                    checked = state.values.multiframeRextureNativeRgb,
                    supportingText = "JPEG only. Renders the JPEG from Rexture's own merged colour instead of re-mosaicking it and running the Demosaic setting. The DNG is unaffected.",
                    enabled = enabled
                ) { dispatch.invoke(SetMultiframeRextureNativeRgb(it)) }
                SettingDivider()
                SettingsSwitchRow(
                    title = "Rexturation",
                    checked = state.values.multiframeRextureDetailRestore,
                    supportingText = "Recovers fine detail the merge softens. Slightly more grain.",
                    enabled = enabled,
                    testTag = SettingsTestTags.row("Multiframe", "rexturation")
                ) { dispatch.invoke(SetMultiframeRextureDetailRestore(it)) }
                SettingDivider()
                DropdownChoiceRow(
                    title = "Rexturation Grain",
                    selected = state.values.multiframeRextureGrain,
                    values = MultiframeRextureGrain.entries,
                    label = { it.label },
                    enabled = enabled && state.values.multiframeRextureDetailRestore,
                    optionText = {
                        when (it) {
                            MultiframeRextureGrain.Even -> "Keeps a fine, even grain; faint texture is a little softer"
                            MultiframeRextureGrain.Full -> "Rexturation at full strength, as before the grain change: more texture and more grain"
                        }
                    },
                    testTag = SettingsTestTags.row("Multiframe", "rexturation_grain")
                ) { dispatch.invoke(SetMultiframeRextureGrain(it)) }
                SettingDivider()
                SettingsSwitchRow(
                    title = "Bracket",
                    checked = state.values.multiframeRextureBracket,
                    supportingText = "Experimental. Takes nine shorter and longer exposures after the shutter: " +
                        "highlights up to 4 stops above white and cleaner shadows. Needs Rawr AE, on lenses " +
                        "that merge viewfinder frames.",
                    enabled = enabled,
                    testTag = SettingsTestTags.row("Multiframe", "bracket")
                ) { dispatch.invoke(SetMultiframeRextureBracket(it)) }
                SettingDivider()
                SettingsSwitchRow(
                    title = "Quad Merge",
                    checked = state.values.multiframeQuadMerge,
                    supportingText = "Experimental. On full-resolution quad lenses, merges the frames as the sensor " +
                        "gives them instead of remosaicing each to Bayer first: more colour detail and faster " +
                        "processing, but moving parts can show colour speckle. Applies the per-position correction " +
                        "itself. Best with 12 or more frames. Other lenses are unaffected.",
                    enabled = enabled,
                    testTag = SettingsTestTags.row("Multiframe", "quad_merge")
                ) { dispatch.invoke(SetMultiframeQuadMerge(it)) }
                SettingDivider()
                DropdownChoiceRow(
                    title = "CPU Alignment",
                    selected = state.values.multiframeCpuAlign,
                    values = MultiframeCpuAlign.entries,
                    label = { it.label },
                    enabled = enabled,
                    optionText = {
                        when (it) {
                            MultiframeCpuAlign.Auto -> "Only on phones whose graphics chip is slow at alignment (learned from your shots)"
                            MultiframeCpuAlign.On -> "Always; can cost a few percent on a fast phone"
                            MultiframeCpuAlign.Off -> "The graphics chip aligns every frame"
                        }
                    },
                    testTag = SettingsTestTags.row("Multiframe", "cpu_align")
                ) { dispatch.invoke(SetMultiframeCpuAlign(it)) }
            }
        }
        if (rexture) {
            SettingsGroup(
                title = "Rexture Quality",
                description = "Quality defaults match Frame v0.3.5. Alignment options affect GPU-aligned companions only; the motion check applies to Rexturation."
            ) {
                DropdownChoiceRow(
                    title = "Alignment search",
                    selected = state.values.rextureNarrowSearch,
                    values = listOf(false, true),
                    label = { if (it) "9 candidates (Performance)" else "81 candidates (Default)" },
                    enabled = enabled,
                    testTag = SettingsTestTags.row("Multiframe", "rexture_alignment_search")
                ) { dispatch.invoke(SetRextureNarrowSearch(it)) }
                SettingDivider()
                DropdownChoiceRow(
                    title = "Alignment pyramid precision",
                    selected = state.values.rextureHalfPyramid,
                    values = listOf(false, true),
                    label = { if (it) "FP16 (Performance)" else "FP32 (Default)" },
                    enabled = enabled,
                    testTag = SettingsTestTags.row("Multiframe", "rexture_pyramid_precision")
                ) { dispatch.invoke(SetRextureHalfPyramid(it)) }
                SettingDivider()
                SettingsSwitchRow(
                    title = "Additional motion check",
                    checked = state.values.rextureFitMotionCheck,
                    supportingText = "Protects fine details against ghosting during Rexturation. On by default.",
                    enabled = enabled && state.values.multiframeRextureDetailRestore,
                    testTag = SettingsTestTags.row("Multiframe", "rexture_fit_motion_check")
                ) { dispatch.invoke(SetRextureFitMotionCheck(it)) }
            }
        }
    }
}

@Composable
private fun MultiframeSlider(
    spec: MultiframeNumericSpec,
    tuning: MultiframeTuning,
    enabled: Boolean,
    dispatch: SettingsDispatch
) {
    StandaloneNumericSliderRow(
        identity = "mf_${spec.parameter.name}",
        label = spec.label,
        supportingText = spec.supportingText,
        minimum = spec.minimum,
        maximum = spec.maximum,
        step = spec.step,
        decimals = spec.decimals,
        value = tuning.value(spec.parameter).coerceIn(spec.minimum, spec.maximum),
        enabled = enabled,
        defaultValue = spec.defaultValue,
        unit = spec.unit,
        valueFormatter = null
    ) { dispatch.invoke(SetMultiframeNumericValue(spec.parameter, it)) }
}

package com.rawr.camera.settings.ui

import androidx.compose.runtime.Composable
import com.rawr.camera.settings.model.MfsrMotion
import com.rawr.camera.settings.model.MfsrScale
import com.rawr.camera.settings.model.MfsrSettings

/** The MFSR part of Multiframe settings, shown while MFSR is the merge. */
@Composable
internal fun MfsrSettingsGroups(mfsr: MfsrSettings, enabled: Boolean, onChange: (MfsrSettings) -> Unit) {
    SettingsGroup(
        title = "MFSR Output",
        description = "The merged DNG holds all three colours for every pixel, so it is larger than a normal RAW; " +
            "lossless compression applies."
    ) {
        DropdownChoiceRow(
            title = "Scale",
            selected = mfsr.scale,
            values = MfsrScale.entries,
            label = { it.label },
            supportingText = "Width and height of the photo compared with the sensor's. The photo always shows the whole view; larger sizes take longer.",
            optionText = {
                when (it) {
                    MfsrScale.X1 -> "Same megapixels, cleaner and sharper: 12.5 MP stays 12.5 MP"
                    MfsrScale.X15 -> "2.25 times the megapixels: 12.5 MP becomes about 28 MP"
                    MfsrScale.X2 -> "4 times the megapixels: 12.5 MP becomes about 50 MP; needs the most frames"
                }
            },
            enabled = enabled,
            testTag = SettingsTestTags.row("Multiframe", "mfsr_scale")
        ) { onChange(mfsr.copy(scale = it)) }
        SettingDivider()
        DropdownChoiceRow(
            title = "Motion",
            selected = mfsr.motion,
            values = MfsrMotion.entries,
            label = { it.label },
            supportingText = "What becomes of things that move. Each part of the photo is judged on its own; what keeps still gets the full detail either way.",
            optionText = {
                when (it) {
                    MfsrMotion.Freeze -> "Moving things stay sharp, as in a single photo"
                    MfsrMotion.Blur -> "Moving things leave trails, like a long exposure. Takes about a second after the press"
                    MfsrMotion.Remove -> "Passing people and cars disappear. Takes about four seconds after the press"
                }
            },
            enabled = enabled,
            testTag = SettingsTestTags.row("Multiframe", "mfsr_motion")
        ) { onChange(mfsr.copy(motion = it)) }
    }
    SettingsGroup(
        title = "MFSR Frames",
        description = "The number of frames is always picked for the scene, from its noise, your hand movement and the free memory."
    ) {
        SettingsSwitchRow(
            title = "Strict frame selection",
            checked = mfsr.strict,
            supportingText = "Collects frames after the press, leaves out soft and drifted ones and waits for better. " +
                "Focus and exposure stay locked meanwhile. Hold still until the viewfinder says you can move. Off uses the frames from just before the press, except for Blur and Remove.",
            enabled = enabled,
            testTag = SettingsTestTags.row("Multiframe", "mfsr_strict")
        ) { onChange(mfsr.copy(strict = it)) }
        SettingDivider()
        SettingsSwitchRow(
            title = "Alignment aid",
            checked = mfsr.guide,
            supportingText = "Shows how far the phone has drifted while the frames are collected after the press.",
            enabled = enabled,
            testTag = SettingsTestTags.row("Multiframe", "mfsr_guide")
        ) { onChange(mfsr.copy(guide = it)) }
    }
}

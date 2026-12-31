package com.rawr.camera.settings.ui

import androidx.compose.runtime.Composable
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
            supportingText = "1.5× and 2× enlarge the centre of the frame to about full size. A box in the viewfinder shows the area.",
            optionText = {
                when (it) {
                    MfsrScale.X1 -> "The whole frame, cleaner and with truer colour detail"
                    MfsrScale.X15 -> "The centre two thirds of each side"
                    MfsrScale.X2 -> "The centre half of each side; needs the most frames"
                }
            },
            enabled = enabled,
            testTag = SettingsTestTags.row("Multiframe", "mfsr_scale")
        ) { onChange(mfsr.copy(scale = it)) }
    }
    SettingsGroup(title = "MFSR Frames") {
        SettingsSwitchRow(
            title = "Auto frame count",
            checked = mfsr.autoFrames,
            supportingText = "Picks the number of frames for the scene from its noise, your hand movement and the free memory.",
            enabled = enabled,
            testTag = SettingsTestTags.row("Multiframe", "mfsr_auto_frames")
        ) { onChange(mfsr.copy(autoFrames = it)) }
        if (!mfsr.autoFrames) {
            SettingDivider()
            StandaloneNumericSliderRow(
                identity = "mfsr_frames",
                label = "Frames",
                supportingText = "More frames: cleaner and more detail, slower, and more time for the subject to move.",
                minimum = MfsrSettings.FRAME_RANGE.first.toFloat(),
                maximum = MfsrSettings.FRAME_RANGE.last.toFloat(),
                step = 1f,
                decimals = 0,
                value = mfsr.frames.toFloat(),
                enabled = enabled,
                defaultValue = MfsrSettings.DEFAULT_FRAMES.toFloat(),
                testTag = SettingsTestTags.row("Multiframe", "mfsr_frames")
            ) { onChange(mfsr.copy(frames = it.toInt())) }
        }
        SettingDivider()
        SettingsSwitchRow(
            title = "Strict frame selection",
            checked = mfsr.strict,
            supportingText = "Collects frames after the press, leaves out soft and drifted ones and waits for better. " +
                "Hold still until the photo is taken; off uses the frames from just before the press.",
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

package com.rawr.camera.settings.ui

import androidx.compose.foundation.layout.*
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import com.rawr.camera.model.ControlSurfaceStyle
import com.rawr.camera.model.GridMode
import com.rawr.camera.settings.architecture.*
import com.rawr.camera.settings.model.*

@Composable
internal fun DisplayControlsSettings(state: SettingsUiState, dispatch: SettingsDispatch) {
    val appearance = state.values.compositionAppearance
    SettingsPageContainer(testTag = SettingsTestTags.sectionRoot("DisplayControls")) {
        SettingsGroup {
            GridModeSettingsRow(state.values.gridMode) { dispatch.invoke(SetGridMode(it)) }
            SettingDivider()
            SettingsSwitchRow(
                title = "Grid within composition crop",
                checked = state.values.compositionGridInside,
                supportingText = "Off: full frame. On: crop region when a photo crop is active.",
                testTag = SettingsTestTags.row("DisplayControls", "composition_grid_inside")
            ) { dispatch.invoke(SetCompositionGridInside(it)) }
            SettingDivider()
            SettingsSwitchRow(
                title = "Level meter",
                checked = state.values.levelMeterEnabled,
                supportingText = "Horizon line for tilt, a pitch gauge for up/down, and a bubble level when the camera points at the sky or ground.",
                testTag = SettingsTestTags.row("DisplayControls", "level_meter")
            ) { dispatch.invoke(SetLevelMeter(it)) }
            SettingDivider()
            ViewfinderResolutionRow(state.values.viewfinderDivisor) { dispatch.invoke(SetViewfinderDivisor(it)) }
            SettingDivider()
            SettingsRow(
                "Monitoring",
                "Focus peaking behavior",
                testTag = SettingsTestTags.row("DisplayControls", "monitoring"),
                onClick = {
                    dispatch.invoke(OpenSection(SettingsSection.Monitoring))
                }
            )
            SettingDivider()
            SettingsRow(
                "Control Style",
                "Capture control surface appearance",
                testTag = SettingsTestTags.row("DisplayControls", "control_style"),
                onClick = {
                    dispatch.invoke(OpenSection(SettingsSection.ControlStyle))
                }
            )
        }
        SettingsGroup(title = "Composition crop", description = "Frameline appearance is shared across all lenses.") {
            SettingsSwitchRow(
                title = "Remember crop presets on relaunch",
                checked = state.values.rememberCompositionSelections,
                supportingText = "Restore each lens’s last composition. Off: start at the native composition on relaunch.",
                testTag = SettingsTestTags.row("DisplayControls", "remember_composition_selections")
            ) { dispatch.invoke(SetRememberCompositionSelections(it)) }
            SettingDivider()
            DropdownChoiceRow("Frameline style", appearance.style, FramelineStyle.entries, { it.name },
                testTag = SettingsTestTags.row("DisplayControls", "composition_style")) {
                dispatch.invoke(SetCompositionAppearance(appearance.copy(style = it)))
            }
            SettingDivider()
            DropdownChoiceRow("Frameline colour", appearance.colour, FramelineColour.entries, { it.name },
                testTag = SettingsTestTags.row("DisplayControls", "composition_colour")) {
                dispatch.invoke(SetCompositionAppearance(appearance.copy(colour = it)))
            }
            SettingDivider()
            DropdownChoiceRow("Frameline thickness", appearance.thickness, FramelineThickness.entries, { it.name },
                testTag = SettingsTestTags.row("DisplayControls", "composition_thickness")) {
                dispatch.invoke(SetCompositionAppearance(appearance.copy(thickness = it)))
            }
            SettingDivider()
            DropdownChoiceRow("Outside dimming", appearance.dimPercent, appearance.dimmingOptions.toList(), { "$it%" },
                supportingText = if (appearance.style == FramelineStyle.None) "Minimum 15% when framelines are hidden." else null,
                testTag = SettingsTestTags.row("DisplayControls", "composition_dimming")) {
                dispatch.invoke(SetCompositionAppearance(appearance.copy(dimPercent = it)))
            }
        }
    }
}

@Composable
internal fun MonitoringSettings(state: SettingsUiState, dispatch: SettingsDispatch) {
    SettingsPageContainer(testTag = SettingsTestTags.sectionRoot("Monitoring")) {
        SettingsGroup(description = "Monitoring overlays are activated from the Capture Screen.") {
            SelectorDropdownRow(
                state,
                ChoiceSelectorKind.PeakingSensitivity,
                dispatch,
                testTag = SettingsTestTags.row("Monitoring", "peaking_sensitivity")
            )
        }
    }
}

@Composable
internal fun ControlStyleSettings(state: SettingsUiState, dispatch: SettingsDispatch) {
    val haptics = LocalSettingsHaptics.current
    SettingsPageContainer(testTag = SettingsTestTags.sectionRoot("ControlStyle")) {
        SettingsGroup(
            description = "Changes only the visual material used by Capture Screen controls. Layout and interaction stay identical."
        ) {
            SettingsSelectionRow(
                title = "Frosted",
                selected = state.values.controlSurfaceStyle == ControlSurfaceStyle.Frosted,
                onClick = {
                    haptics.detent()
                    dispatch.invoke(SetControlSurfaceStyle(ControlSurfaceStyle.Frosted))
                }
            )
            SettingDivider()
            SettingsSelectionRow(
                title = "Basic",
                selected = state.values.controlSurfaceStyle == ControlSurfaceStyle.Basic,
                onClick = {
                    haptics.detent()
                    dispatch.invoke(SetControlSurfaceStyle(ControlSurfaceStyle.Basic))
                }
            )
        }
    }
}

@Composable
private fun GridModeSettingsRow(selected: GridMode, onSelect: (GridMode) -> Unit) {
    val expanded = androidx.compose.runtime.remember { androidx.compose.runtime.mutableStateOf(false) }
    val labels =
        mapOf(
            GridMode.Off to "Off",
            GridMode.Thirds to "Rule of thirds",
            GridMode.FourByFour to "4 × 4",
            GridMode.Cross to "Crosshair"
        )
    Box {
        SettingsRow("Grid", labels.getValue(selected), onClick = { expanded.value = true })
        DropdownMenu(expanded = expanded.value, onDismissRequest = { expanded.value = false }) {
            GridMode.entries.forEach { mode ->
                DropdownMenuItem(
                    text = { Text(labels.getValue(mode)) },
                    onClick = {
                        onSelect(mode)
                        expanded.value = false
                    }
                )
            }
        }
    }
}

@Composable
private fun ViewfinderResolutionRow(divisor: Int, onSelect: (Int) -> Unit) {
    val expanded = remember { mutableStateOf(false) }
    // Divisor of the preview size the viewfinder look renders at. Film sim
    // never renders above High, so Full and High look the same there.
    val labels = mapOf(1 to "Full", 2 to "High", 3 to "Balanced", 4 to "Fast")
    Box {
        SettingsRow(
            "Viewfinder Resolution",
            labels.getValue(divisor.coerceIn(1, 4)),
            supportingText = "Lower resolution reduces GPU load and heat. Photos and video are not affected.",
            testTag = SettingsTestTags.row("DisplayControls", "viewfinder_resolution"),
            onClick = { expanded.value = true }
        )
        DropdownMenu(expanded = expanded.value, onDismissRequest = { expanded.value = false }) {
            labels.forEach { (value, label) ->
                DropdownMenuItem(
                    text = { Text(label) },
                    onClick = {
                        onSelect(value)
                        expanded.value = false
                    }
                )
            }
        }
    }
}

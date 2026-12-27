package com.rawr.camera.settings.ui

import com.rawr.camera.i18n.tr
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.TextButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.Alignment
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import com.rawr.camera.model.ControlSurfaceStyle
import com.rawr.camera.model.GridMode
import com.rawr.camera.model.LevelMeterStyle
import com.rawr.camera.settings.architecture.*
import com.rawr.camera.settings.model.*

@Composable
internal fun DisplayControlsSettings(state: SettingsUiState, dispatch: SettingsDispatch) {
    val appearance = state.values.compositionAppearance
    SettingsPageContainer(
        testTag = SettingsTestTags.sectionRoot("DisplayControls"),
        anchorRequest = LocalSettingsAnchorRequest.current
    ) {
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
            SettingsAnchor(SettingsScrollTarget.LevelMeter) {
                SettingsSwitchRow(
                    title = "Level meter",
                    checked = state.values.levelMeterEnabled,
                    supportingText = "Show roll and pitch alignment in the viewfinder.",
                    testTag = SettingsTestTags.row("DisplayControls", "level_meter")
                ) { dispatch.invoke(SetLevelMeter(it)) }
                SettingDivider()
                DropdownChoiceRow(
                    "Level style",
                    state.values.levelMeterStyle,
                    LevelMeterStyle.entries,
                    { it.name },
                    testTag = SettingsTestTags.row("DisplayControls", "level_meter_style")
                ) {
                    dispatch.invoke(SetLevelMeterStyle(it))
                }
            }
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
        SettingsGroup(title = "Exposure controls") {
            DropdownChoiceRow(
                "Exposure step",
                state.values.manualExposureStep,
                com.rawr.camera.model.ManualExposureStep.entries,
                { it.label },
                supportingText = "Adjustment increments for manual ISO and shutter speed.",
                testTag = SettingsTestTags.row("DisplayControls", "manual_exposure_step")
            ) { dispatch.invoke(SetManualExposureStep(it)) }
        }
        SettingsAnchor(SettingsScrollTarget.ScreenBrightnessBoost) {
            ScreenBrightnessBoostSettings(state.values.screenBrightnessBoost, dispatch)
        }
        SettingsAnchor(SettingsScrollTarget.FnShortcuts) {
            FnShortcutSettings(state, dispatch)
        }
        SettingsAnchor(SettingsScrollTarget.AspectRatio) {
            GlobalAspectPresetGroup(state.values.globalCompositionAspects, dispatch)
        }
        SettingsAnchor(SettingsScrollTarget.CompositionViewfinder) {
            SettingsGroup(title = "Viewfinder mode") {
                DropdownChoiceRow("Viewfinder mode", state.values.compositionViewfinderMode,
                    CompositionViewfinderMode.entries, { it.name },
                    supportingText = "OVF: full view with framelines. EVF: preview the final composition. Both retain the same capture geometry.",
                    testTag = SettingsTestTags.row("DisplayControls", "composition_viewfinder")) {
                    dispatch.invoke(SetCompositionViewfinderMode(it))
                }
            }
        }
        SettingsGroup(title = "Composition crop", description = "Frameline appearance applies to OVF only and is shared across all lenses.") {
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
private fun ScreenBrightnessBoostSettings(value: ScreenBrightnessBoost, dispatch: SettingsDispatch) {
    SettingsGroup(title = "Screen brightness boost") {
        SettingsSwitchRow(
            title = "Screen brightness boost",
            checked = value.enabled,
            supportingText = "Use the selected screen brightness only on the capture screen.",
            testTag = SettingsTestTags.row("DisplayControls", "screen_brightness_boost")
        ) { dispatch.invoke(SetScreenBrightnessBoostEnabled(it)) }
        SettingDivider()
        StandaloneNumericSliderRow(
            identity = "screen_brightness_boost_percent",
            label = "Boost brightness",
            minimum = ScreenBrightnessBoost.MIN_PERCENT.toFloat(),
            maximum = ScreenBrightnessBoost.MAX_PERCENT.toFloat(),
            step = ScreenBrightnessBoost.STEP_PERCENT.toFloat(),
            decimals = 0,
            value = value.percent.toFloat(),
            defaultValue = ScreenBrightnessBoost.DEFAULT_PERCENT.toFloat(),
            unit = "%"
        ) { dispatch.invoke(SetScreenBrightnessBoostPercent(it.toInt())) }
        SettingDivider()
        SettingsSwitchRow(
            title = "Remember boost on relaunch",
            checked = value.rememberOnRelaunch,
            supportingText = "Restore the last on/off state when the camera is relaunched. Off: start with normal brightness.",
            testTag = SettingsTestTags.row("DisplayControls", "screen_brightness_boost_remember")
        ) { dispatch.invoke(SetRememberScreenBrightnessBoost(it)) }
    }
}

@Composable
private fun GlobalAspectPresetGroup(value: GlobalCompositionAspects, dispatch: SettingsDispatch) {
    val aspects = value.sanitized()
    val presets = aspects.presets
    var editing by remember { mutableStateOf<Int?>(null) }
    SettingsGroup(title = "Aspect ratio", description = "Cycle through Native and up to three photo presets. " +
        "Drag to reorder, uncheck to disable, tap to edit.") {
        SettingsRow("Native", "Full sensor (fixed)")
        SettingDivider()
        ReorderablePresetList(
            presets = presets,
            title = { it.label },
            isEnabled = { it.enabled },
            rowTag = { SettingsTestTags.row("DisplayControls", "aspect_preset_${it + 1}") },
            onMove = { from, to ->
                dispatch.invoke(MoveCompositionAspectPreset(from, to))
            },
            onEnabledChange = { index, enabled ->
                dispatch.invoke(SetCompositionAspectPreset(index,
                    presets[index].copy(enabled = enabled)))
            },
            onEdit = { editing = it },
            onDelete = { dispatch.invoke(RemoveCompositionAspectPreset(it)) }
        )
        SettingDivider()
        SettingsRow("Add aspect ratio preset", "${presets.size}/${GlobalCompositionAspects.MAX_PRESETS}",
            enabled = presets.size < GlobalCompositionAspects.MAX_PRESETS,
            testTag = SettingsTestTags.row("DisplayControls", "aspect_add"), onClick = { editing = -1 })
    }
    editing?.let { index ->
        val existing = presets.getOrNull(index)
        val adding = index == -1
        if ((!adding && existing != null) || (adding && presets.size < GlobalCompositionAspects.MAX_PRESETS)) {
            val initial = existing ?: GlobalCompositionAspects.defaultPresets().firstOrNull { candidate ->
                presets.none { it.choice == candidate.choice }
            } ?: CompositionAspect(CompositionAspectChoice.ThreeTwo)
            var draft by remember(index, existing) { mutableStateOf(initial) }
            var width by remember(index, existing) { mutableStateOf(initial.customWidth.takeIf { it > 0 }?.toString() ?: "4") }
            var height by remember(index, existing) { mutableStateOf(initial.customHeight.takeIf { it > 0 }?.toString() ?: "3") }
            val next = if (draft.choice == CompositionAspectChoice.Custom)
                draft.copy(customWidth = width.toIntOrNull() ?: 0, customHeight = height.toIntOrNull() ?: 0) else draft
            val tag = SettingsTestTags.row("DisplayControls", "aspect_editor")
            AlertDialog(
                onDismissRequest = { editing = null },
                title = { Text(tr(if (adding) "Add aspect ratio" else "Edit aspect ratio")) },
                text = {
                    Column {
                        DropdownChoiceRow("Aspect ratio", draft.choice,
                            CompositionAspectChoice.entries.filter { it != CompositionAspectChoice.Native },
                            { it.label }, testTag = "${tag}_choice") { choice -> draft = draft.copy(choice = choice) }
                        if (draft.choice == CompositionAspectChoice.Custom) {
                            Row(Modifier.fillMaxWidth().padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp),
                                verticalAlignment = Alignment.CenterVertically) {
                                OutlinedTextField(width, { width = it }, modifier = Modifier.weight(1f).testTag("${tag}_width"),
                                    label = { Text(tr("Width (W)")) }, singleLine = true,
                                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                                    isError = (width.toIntOrNull() ?: 0) !in 1..10000)
                                Text(":")
                                OutlinedTextField(height, { height = it }, modifier = Modifier.weight(1f).testTag("${tag}_height"),
                                    label = { Text(tr("Height (H)")) }, singleLine = true,
                                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                                    isError = (height.toIntOrNull() ?: 0) !in 1..10000)
                            }
                            if (!next.isValid) Text(tr("Use whole numbers 1–10000, within 1:10–10:1."),
                                color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall)
                        }

                    }
                },
                confirmButton = { TextButton(enabled = next.isValid && !next.isNative,
                    modifier = Modifier.testTag("${tag}_save"), onClick = {
                        dispatch.invoke(SetCompositionAspectPreset(if (adding) presets.size else index, next))
                        editing = null
                    }) { Text(tr("Save")) } },
                dismissButton = { TextButton(onClick = { editing = null }) { Text(tr("Cancel")) } }
            )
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
                    text = { Text(tr(labels.getValue(mode))) },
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
                    text = { Text(tr(label)) },
                    onClick = {
                        onSelect(value)
                        expanded.value = false
                    }
                )
            }
        }
    }
}

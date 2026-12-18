package com.rawr.camera.settings.ui

import androidx.compose.runtime.Composable
import com.rawr.camera.model.CaptureElement
import com.rawr.camera.model.CaptureMode
import com.rawr.camera.model.ControlSlot
import com.rawr.camera.settings.architecture.*
import com.rawr.camera.settings.model.*

private val FnOptions = listOf<CaptureElement?>(
    null,
    CaptureElement.Multiframe,
    CaptureElement.CompositionAspect,
    CaptureElement.CompositionViewfinder,
    CaptureElement.LevelMeter,
    CaptureElement.ScreenBrightnessBoost,
    CaptureElement.FilmSim,
    CaptureElement.Mem
)

private fun fnLabel(element: CaptureElement?): String = when (element) {
    null -> "None"
    CaptureElement.Multiframe -> "Multi"
    CaptureElement.CompositionAspect -> "Aspect Ratio"
    CaptureElement.CompositionViewfinder -> "Viewfinder mode"
    CaptureElement.LevelMeter -> "Level"
    CaptureElement.ScreenBrightnessBoost -> "Screen brightness boost"
    CaptureElement.FilmSim -> "Film"
    CaptureElement.Mem -> "Memory Recall (MEM)"
    else -> element.label
}

@Composable
internal fun FnShortcutSettings(
    state: SettingsUiState,
    dispatch: SettingsDispatch
) {
    val arrangement = state.values.controlArrangement
    val first = ControlSlot.ShutterRightTop
    val second = ControlSlot.ShutterRightBottom

    val fn1 = arrangement.element(CaptureMode.Photo, first)
    val fn2 = arrangement.element(CaptureMode.Photo, second)

    // Preserve existing custom assignments and prevent duplicates.
    fun options(
        selected: CaptureElement?,
        other: CaptureElement?
    ): List<CaptureElement?> {
        val available = FnOptions.filter {
            it == null || it != other
        }
        return if (selected in available) available
        else available + selected
    }

    SettingsGroup(
        title = "Fn shortcuts",
        description = "Assign shortcuts beside the shutter button. " +
            "Selecting a function already assigned elsewhere swaps the two controls."
    ) {
        DropdownChoiceRow(
            "Fn1",
            fn1,
            options(fn1, fn2),
            ::fnLabel,
            testTag = SettingsTestTags.row("DisplayControls", "fn1")
        ) {
            dispatch.invoke(SetFnShortcut(first, it))
        }

        SettingDivider()

        DropdownChoiceRow(
            "Fn2",
            fn2,
            options(fn2, fn1),
            ::fnLabel,
            testTag = SettingsTestTags.row("DisplayControls", "fn2")
        ) {
            dispatch.invoke(SetFnShortcut(second, it))
        }
    }
}

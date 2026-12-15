package com.rawr.camera.ui.controls

import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import com.rawr.camera.model.CaptureMode
import com.rawr.camera.model.ControlSlot
import com.rawr.camera.settings.model.SettingsScrollTarget
import com.rawr.camera.ui.CaptureButton
import com.rawr.camera.ui.CaptureText

internal fun isPhotoFnSlot(
    context: ElementContext,
    slot: ControlSlot
): Boolean =
    context.state.captureMode == CaptureMode.Photo &&
        !context.quick.arrangement.minimal &&
        (slot == ControlSlot.ShutterRightTop ||
            slot == ControlSlot.ShutterRightBottom)

@Composable
internal fun FnShortcutPlaceholder(
    context: ElementContext,
    slot: ControlSlot,
    modifier: Modifier
) {
    val label =
        if (slot == ControlSlot.ShutterRightTop) "FN1"
        else "FN2"

    CaptureButton(
        tag = "capture_${label.lowercase()}_unassigned",
        description = "$label unassigned. Hold to configure.",
        modifier = modifier,
        onClick = {},
        onHold = {
            context.onOpenDisplayControls(SettingsScrollTarget.FnShortcuts)
        },
        holdLabel = "Fn shortcut settings"
    ) {
        CaptureText(
            label,
            context.mutedLabel.copy(alpha = .55f),
            context.state.orientation,
            size = 12,
            overPreview = context.overPreview
        )
    }
}

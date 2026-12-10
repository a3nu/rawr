package com.rawr.camera.ui.viewfinder

import androidx.compose.foundation.Canvas
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.unit.dp
import com.rawr.camera.model.CaptureUiState
import com.rawr.camera.model.compositionBounds
import com.rawr.camera.settings.model.CompositionAppearance
import com.rawr.camera.settings.model.CompositionPreset
import com.rawr.camera.settings.model.FramelineColour
import com.rawr.camera.settings.model.FramelineStyle
import com.rawr.camera.settings.model.FramelineThickness
import com.rawr.camera.ui.CaptureTestTags

/** Draw-only overlay: AF/AE and the preview surface remain exactly as upstream. */
@Composable
internal fun CompositionFramelines(
    state: CaptureUiState, config: CompositionAppearance, preset: CompositionPreset, modifier: Modifier
) {
    Canvas(modifier.testTag(CaptureTestTags.COMPOSITION_FRAMELINES)) {
        val rawWidth = state.compositionPreviewWidth
        val rawHeight = state.compositionPreviewHeight
        val full = compositionBounds(size.width, size.height, rawWidth, rawHeight, 1.0)
        val crop = compositionBounds(size.width, size.height, rawWidth, rawHeight, preset.factor)
        val dim = Color.Black.copy(alpha = config.dimPercent / 100f)
        // Four disjoint rectangles, so corners do not get dimmed twice.
        if (config.dimPercent > 0) {
            drawRect(dim, Offset(full.left, full.top), Size(full.width, crop.top - full.top))
            drawRect(dim, Offset(full.left, crop.bottom), Size(full.width, full.bottom - crop.bottom))
            drawRect(dim, Offset(full.left, crop.top), Size(crop.left - full.left, crop.height))
            drawRect(dim, Offset(crop.right, crop.top), Size(full.right - crop.right, crop.height))
        }
        if (config.style == FramelineStyle.None) return@Canvas
        val colour = when (config.colour) {
            FramelineColour.White -> Color.White
            FramelineColour.Black -> Color.Black
            FramelineColour.Yellow -> Color.Yellow
            FramelineColour.Green -> Color.Green
            FramelineColour.Red -> Color.Red
            FramelineColour.Blue -> Color.Blue
        }
        val strokeWidth = when (config.thickness) {
            FramelineThickness.Thin -> 1.dp.toPx()
            FramelineThickness.Medium -> 2.dp.toPx()
            FramelineThickness.Thick -> 3.dp.toPx()
        }
        val effect = when (config.style) {
            FramelineStyle.Dotted -> PathEffect.dashPathEffect(floatArrayOf(strokeWidth, 3.dp.toPx()))
            FramelineStyle.Dashed -> PathEffect.dashPathEffect(floatArrayOf(7.dp.toPx(), 4.dp.toPx()))
            else -> null
        }
        drawRect(colour, Offset(crop.left, crop.top), Size(crop.width, crop.height),
            style = Stroke(width = strokeWidth, cap = if (config.style == FramelineStyle.Dotted) StrokeCap.Round else StrokeCap.Butt,
                pathEffect = effect))
    }
}

package com.rawr.camera.ui.viewfinder

import androidx.compose.foundation.Canvas
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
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
        // New styles only affect the overlay; all coordinates use the same crop bounds.
        if (config.style == FramelineStyle.Corners || config.style == FramelineStyle.Classic ||
            config.style == FramelineStyle.Hybrid || config.style == FramelineStyle.Ticks) {
            val left = crop.left
            val top = crop.top
            val right = crop.right
            val bottom = crop.bottom
            val path = Path()
            if (config.style == FramelineStyle.Ticks) {
                // Centred marks occupy 15% of each edge.
                val midX = left + crop.width / 2f
                val midY = top + crop.height / 2f
                val halfX = crop.width * 0.075f
                val halfY = crop.height * 0.075f
                path.moveTo(midX - halfX, top)
                path.lineTo(midX + halfX, top)
                path.moveTo(midX - halfX, bottom)
                path.lineTo(midX + halfX, bottom)
                path.moveTo(left, midY - halfY)
                path.lineTo(left, midY + halfY)
                path.moveTo(right, midY - halfY)
                path.lineTo(right, midY + halfY)
            } else {
                // Classic leaves a 15% centre gap; Corners and Hybrid use 20% arms.
                val fraction = if (config.style == FramelineStyle.Classic) 0.425f else 0.2f
                val dx = crop.width * fraction
                val dy = crop.height * fraction
                if (config.style == FramelineStyle.Hybrid) {
                    // A finer dotted border beneath the solid corner brackets.
                    val dotWidth = strokeWidth * 0.6f
                    drawRect(colour, Offset(left, top), Size(crop.width, crop.height),
                        style = Stroke(width = dotWidth, cap = StrokeCap.Round,
                            pathEffect = PathEffect.dashPathEffect(floatArrayOf(dotWidth, 3.dp.toPx()))))
                }
                path.moveTo(left, top + dy)
                path.lineTo(left, top)
                path.lineTo(left + dx, top)
                path.moveTo(right - dx, top)
                path.lineTo(right, top)
                path.lineTo(right, top + dy)
                path.moveTo(right, bottom - dy)
                path.lineTo(right, bottom)
                path.lineTo(right - dx, bottom)
                path.moveTo(left + dx, bottom)
                path.lineTo(left, bottom)
                path.lineTo(left, bottom - dy)
            }
            drawPath(path, colour, style = Stroke(width = strokeWidth, cap = StrokeCap.Butt))
            return@Canvas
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

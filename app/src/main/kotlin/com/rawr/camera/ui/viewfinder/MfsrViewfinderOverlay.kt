package com.rawr.camera.ui.viewfinder

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.rawr.camera.i18n.tr
import com.rawr.camera.integration.MfsrCollector
import com.rawr.camera.integration.Pointing
import com.rawr.camera.model.CaptureUiState
import com.rawr.camera.model.MfsrQuickState
import com.rawr.camera.ui.CaptureTestTags
import com.rawr.camera.ui.ViewfinderTextStyle

/** Drift, as a part of the limit, from which the alignment aid warns. */
private const val DRIFT_WARNING = 0.7f

/**
 * MFSR over the viewfinder: which merge the next photo gets on this lens, the frames gathered while collecting after
 * the press, and the alignment aid. The box for the scale is drawn with the framelines.
 */
@Composable
internal fun MfsrViewfinderOverlay(mfsr: MfsrQuickState, state: CaptureUiState, modifier: Modifier) {
    val progress by MfsrCollector.progress.collectAsStateWithLifecycle()
    val collecting = progress
    val drift = collecting?.offset?.length ?: 0f
    val text = when {
        !mfsr.runsOn(state) -> tr("MFSR isn't available on this lens · Rexture merges")
        collecting == null -> "MFSR ${mfsr.scale.label}"
        drift >= 1f -> tr("Too far · move back to the centre")
        drift >= DRIFT_WARNING -> tr("Drifting · move back to the centre")
        else -> "MFSR ${collecting.good}/${collecting.target}"
    }
    Box(modifier) {
        Text(
            text,
            color = if (drift >= DRIFT_WARNING) guideColour(drift) else Color.White,
            fontSize = 12.sp,
            textAlign = TextAlign.Center,
            style = ViewfinderTextStyle,
            modifier = Modifier
                .align(Alignment.TopCenter)
                .padding(top = 12.dp)
                .widthIn(max = 320.dp)
                .background(Color.Black.copy(alpha = .45f), RoundedCornerShape(12.dp))
                .padding(horizontal = 10.dp, vertical = 4.dp)
                .testTag(CaptureTestTags.MFSR_STATUS)
        )
        collecting?.offset?.let { MfsrGuide(it, Modifier.align(Alignment.Center)) }
    }
}

private fun guideColour(drift: Float): Color = when {
    drift >= 1f -> Color(0xFFFF5252)
    drift >= DRIFT_WARNING -> Color(0xFFFFC107)
    else -> Color.White
}

/** A cross where the photo started, a circle at the drift limit, and a dot where the phone points now. */
@Composable
private fun MfsrGuide(offset: Pointing, modifier: Modifier) {
    val colour = guideColour(offset.length)
    Canvas(modifier.size(160.dp).testTag(CaptureTestTags.MFSR_GUIDE)) {
        val stroke = 1.5.dp.toPx()
        val limit = size.minDimension * 0.4f
        val arm = 10.dp.toPx()
        drawCircle(colour.copy(alpha = .6f), limit, center, style = Stroke(stroke))
        drawLine(Color.White, center - Offset(arm, 0f), center + Offset(arm, 0f), stroke)
        drawLine(Color.White, center - Offset(0f, arm), center + Offset(0f, arm), stroke)
        // Past the limit the dot stays at the edge of the drawing.
        val length = offset.length
        val shown = if (length > 1.2f) 1.2f / length else 1f
        drawCircle(colour, 5.dp.toPx(), center + Offset(offset.x * limit * shown, offset.y * limit * shown))
    }
}

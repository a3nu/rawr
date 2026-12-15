package com.rawr.camera.ui.viewfinder

import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.unit.dp

private const val OUTER_DP = 42f
private const val INNER_DP = 19f
private const val CENTRE_HALF_DP = 14f
private const val STROKE_DP = 1.5f
private const val PITCH_DP_PER_DEG = 2f
private const val MAX_PITCH_DEG = 16f

/**
 * RAWR Frame three-segment electronic horizon.
 *
 * Fixed side segments confirm roll alignment.
 * The moving centre segment confirms pitch alignment.
 * Uses the existing smoothed LevelReading without
 * introducing independent sensor or alignment logic.
 */
internal fun DrawScope.drawHorizon(
    reading: LevelReading,
    green: Color,
    white: Color,
    shadow: Color
) {
    val c = center

    val outer = OUTER_DP.dp.toPx()
    val inner = INNER_DP.dp.toPx()
    val halfCentre = CENTRE_HALF_DP.dp.toPx()
    val stroke = STROKE_DP.dp.toPx()

    val rollColor =
        if (reading.rollLevel) green else white

    val pitchColor =
        if (reading.pitchLevel) green else white

    val angle =
        if (reading.rollLevel) 0f else reading.rollDeg

    val pitchOffset =
        if (reading.pitchLevel) 0f
        else reading.elevationDeg
            .coerceIn(-MAX_PITCH_DEG, MAX_PITCH_DEG) *
            PITCH_DP_PER_DEG.dp.toPx()

    rotate(reading.quadrant.toFloat(), c) {
        // Left fixed segment.
        horizonMark(
            rollColor, shadow,
            Offset(c.x - outer, c.y),
            Offset(c.x - inner, c.y),
            stroke
        )

        // Right fixed segment.
        horizonMark(
            rollColor, shadow,
            Offset(c.x + inner, c.y),
            Offset(c.x + outer, c.y),
            stroke
        )

        // Centre segment moves for pitch and rotates for roll.
        val movingCentre = Offset(c.x, c.y + pitchOffset)

        rotate(angle, movingCentre) {
            horizonMark(
                pitchColor, shadow,
                Offset(movingCentre.x - halfCentre, movingCentre.y),
                Offset(movingCentre.x + halfCentre, movingCentre.y),
                stroke
            )
        }
    }
}

/** Dark underlay maintains visibility against bright scenes. */
private fun DrawScope.horizonMark(
    color: Color,
    shadow: Color,
    start: Offset,
    end: Offset,
    width: Float
) {
    drawLine(
        shadow, start, end,
        width + 1.dp.toPx(),
        StrokeCap.Round
    )

    drawLine(
        color, start, end,
        width,
        StrokeCap.Round
    )
}

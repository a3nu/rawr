package com.rawr.camera.integration

import com.rawr.camera.model.ManualExposureChoices
import kotlin.math.roundToLong

/** Conventional camera markings, represented by their actual requested ISO or nanosecond values. */
internal object StandardExposureGrid {
    data class IsoGrid(val values: List<Int>, val choices: ManualExposureChoices)
    data class ShutterGrid(val values: List<Long>, val choices: ManualExposureChoices)

    private val isoFull = listOf(1, 2, 3, 6, 12, 25, 50, 100, 200, 400, 800, 1600, 3200, 6400,
        12800, 25600, 51200, 102400, 204800, 409600, 819200)
    private val isoThird = isoFull + listOf(4, 5, 8, 10, 16, 20, 32, 40, 64, 80, 125, 160,
        250, 320, 500, 640, 1000, 1250, 2000, 2500, 4000, 5000, 8000, 10000, 16000,
        20000, 32000, 40000, 64000, 80000, 128000, 160000, 256000, 320000, 512000, 640000)
    private val isoHalf = isoFull + listOf(4, 9, 18, 35, 70, 140, 280, 560, 1100, 2200,
        4500, 9000, 18000, 36000, 72000, 144000, 288000, 576000)

    fun iso(min: Int, max: Int, fine: List<Int>): IsoGrid {
        fun bounded(grid: List<Int>) = (grid.filter { it in min..max } + min + max).distinct().sorted()
        val third = bounded(isoThird)
        val half = bounded(isoHalf)
        val full = bounded(isoFull)
        fun ids(values: List<Int>) = values.mapTo(mutableSetOf()) { "iso:$it" }
        return IsoGrid(
            (fine + third + half + full).distinct().sorted(),
            ManualExposureChoices(ids(fine), ids(third), ids(half), ids(full))
        )
    }

    // Full stops use the familiar rounded reciprocal speeds (1/15, 1/30, 1/60, 1/125...).
    private fun seconds(value: Double): Pair<Long, String> =
        (value * 1_000_000_000).roundToLong() to "${value.toString().removeSuffix(".0")}s"
    private fun reciprocal(value: Double): Pair<Long, String> =
        (1_000_000_000 / value).roundToLong() to "1/${value.toString().removeSuffix(".0")}"
    private fun seconds(vararg values: Double) = values.map { seconds(it) }
    private fun reciprocals(vararg values: Double) = values.map { reciprocal(it) }

    private val fullShutter = seconds(120.0, 60.0, 30.0, 15.0, 8.0, 4.0, 2.0, 1.0) +
        reciprocals(2.0, 4.0, 8.0, 15.0, 30.0, 60.0, 125.0, 250.0, 500.0, 1000.0,
            2000.0, 4000.0, 8000.0, 16000.0, 32000.0, 64000.0, 128000.0)
    private val thirdShutter = fullShutter + seconds(100.0, 80.0, 50.0, 40.0, 25.0, 20.0, 13.0, 10.0,
        6.0, 5.0, 3.2, 2.5, 1.6, 1.3, 0.8, 0.6) +
        reciprocals(2.5, 3.0, 5.0, 6.0, 10.0, 13.0, 20.0, 25.0, 40.0, 50.0, 80.0, 100.0,
            160.0, 200.0, 320.0, 400.0, 640.0, 800.0, 1250.0, 1600.0, 2500.0, 3200.0,
            5000.0, 6400.0, 10000.0, 12800.0, 20000.0, 25600.0, 40000.0, 51200.0, 80000.0, 102400.0)
    private val halfShutter = fullShutter + seconds(90.0, 45.0, 20.0, 11.0, 6.0, 3.0, 1.5, 0.7) +
        reciprocals(3.0, 6.0, 11.0, 22.0, 45.0, 90.0, 180.0, 350.0, 750.0, 1500.0,
            3000.0, 6000.0, 12000.0, 24000.0, 48000.0, 96000.0)

    fun shutter(min: Long, max: Long, fine: List<Long>): ShutterGrid {
        fun bounded(grid: List<Pair<Long, String>>): List<Long> =
            (grid.map { it.first }.filter { it in min..max } + min + max).distinct().sorted()
        val third = bounded(thirdShutter)
        val half = bounded(halfShutter)
        val full = bounded(fullShutter)
        fun ids(values: List<Long>) = values.mapTo(mutableSetOf()) { "ss:$it" }
        val labels = (thirdShutter + halfShutter).filter { it.first in min..max }
            .associate { (ns, label) -> "ss:$ns" to label }
        return ShutterGrid(
            (fine + third + half + full).distinct().sorted(),
            ManualExposureChoices(ids(fine), ids(third), ids(half), ids(full), labels)
        )
    }
}

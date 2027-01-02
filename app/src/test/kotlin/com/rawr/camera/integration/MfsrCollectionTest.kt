package com.rawr.camera.integration

import kotlin.math.abs
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

class MfsrCollectionTest {
    private val ms = 1_000_000L
    private val optics = MfsrOptics(noiseSigma = .01f, focalPx = 3000f, shortSidePx = 3000f, memoryFrames = 30)

    /** Readings every 5 ms from 0; [rateY] in rad/s at a time in ms. */
    private fun motion(untilMs: Int, rateY: (Int) -> Float) = MotionPath().apply {
        for (t in 0..untilMs step 5) add(t * ms, 0f, rateY(t))
    }

    private fun frames(count: Int, exposureMs: Long = 10) = List(count) { CollectedFrame((100 + it * 40L) * ms, exposureMs * ms, 400) }

    @Test fun turningLeftPointsLeftAndUpwardsPointsUp() {
        val left = motion(1000) { .01f }
        val at = assertNotNull(left.at(1000 * ms, 3000f))
        assertEquals(-30f, at.x, .01f)
        assertEquals(0f, at.y, .01f)
        val up = MotionPath().apply { for (t in 0..1000 step 5) add(t * ms, .01f, 0f) }
        assertEquals(-30f, assertNotNull(up.at(1000 * ms, 3000f)).y, .01f)
    }

    @Test fun readsBetweenSamplesAndNotOutsideThem() {
        val path = motion(1000) { .01f }
        assertEquals(-15.075f, assertNotNull(path.at(502_500_000L, 3000f)).x, .01f)
        assertNull(path.at(-1, 3000f))
        assertNull(path.at(2000 * ms, 3000f))
        // An older time after the buffer wrapped is gone, the newest stay right.
        val small = MotionPath(capacity = 50).apply { for (t in 0..1000 step 5) add(t * ms, 0f, .01f) }
        assertNull(small.at(100 * ms, 3000f))
        assertEquals(3f, abs(assertNotNull(small.at(1000 * ms, 3000f)).x - assertNotNull(small.at(900 * ms, 3000f)).x), .01f)
    }

    @Test fun aGapInTheReadingsStartsOver() {
        val path = motion(500) { .01f }
        path.add(5000 * ms, 0f, .01f)
        assertNull(path.at(400 * ms, 3000f))
        assertEquals(0f, assertNotNull(path.at(5000 * ms, 3000f)).x)
    }

    @Test fun movementIsTheTypicalStep() {
        assertEquals(.99f, motion(1000) { .01f }.movement(1000 * ms, 33 * ms, 12, 3000f), .02f)
        assertEquals(0f, MotionPath().movement(1000 * ms, 33 * ms, 12, 3000f))
    }

    @Test fun noticesAPhoneThatSettledJustBeforeThePress() {
        val step = 33 * ms
        // Moving at .1 rad/s (10 px a frame) until 120 ms before the press.
        val settled = motion(1000) { if (it < 880) .1f else .002f }
        assertTrue(settled.settledJustNow(1000 * ms, step, 12, 3000f))
        // Steady all along, moving all along, or moving only long before: the frames in memory are as good as new ones.
        assertTrue(!motion(1000) { .002f }.settledJustNow(1000 * ms, step, 12, 3000f))
        assertTrue(!motion(1000) { .1f }.settledJustNow(1000 * ms, step, 12, 3000f))
        assertTrue(!motion(1000) { if (it < 500) .1f else .002f }.settledJustNow(1000 * ms, step, 12, 3000f))
        assertTrue(!MotionPath().settledJustNow(1000 * ms, step, 12, 3000f))
    }

    @Test fun strictLeavesOutTheBlurredFrame() {
        // A jolt during the third frame only, back and forth so nothing drifts.
        val jolt = motion(2000) { t -> if (t in 181..185) .5f else if (t in 186..190) -.5f else 0f }
        val picker = MfsrFramePicker(4, strict = true, optics)
        val seen = frames(6)
        val origin = jolt.at(90 * ms, optics.focalPx)
        val good = picker.good(seen, jolt, 0, origin)
        assertEquals(seen - seen[2], good)
        assertEquals(4, picker.choose(seen, jolt, 0, origin).size)
        assertTrue(seen[2].timestampNs !in picker.choose(seen, jolt, 0, origin))
        // Without strict selection it stays.
        assertEquals(seen, MfsrFramePicker(6, strict = false, optics).good(seen, jolt, 0, origin))
    }

    @Test fun strictLeavesOutDriftedFrames() {
        // 0.5 rad/s for the last frames: past 12% of the short side within 240 ms.
        val drift = motion(2000) { t -> if (t > 260) .5f else 0f }
        val picker = MfsrFramePicker(8, strict = true, optics)
        val seen = frames(20, exposureMs = 1)
        val good = picker.good(seen, drift, 0, drift.at(90 * ms, optics.focalPx))
        assertTrue(good.isNotEmpty() && good.size < seen.size)
        assertEquals(seen.take(good.size), good)
        assertEquals(360f, picker.driftLimitPx, .1f)
    }

    @Test fun anExposureChangeFailsAFrameEitherWay() {
        val still = motion(2000) { 0f }
        val seen = frames(5).toMutableList().also { it[4] = it[4].copy(iso = 800) }
        for (strict in listOf(false, true))
            assertEquals(seen.take(4), MfsrFramePicker(5, strict, optics).good(seen, still, 0, still.at(0, 3000f)))
    }

    @Test fun tooFewGoodFramesAreToppedUpToFour() {
        val drift = motion(2000) { t -> if (t > 120) 2f else 0f }
        val seen = frames(10, exposureMs = 1)
        val picker = MfsrFramePicker(8, strict = true, optics)
        val origin = drift.at(90 * ms, optics.focalPx)
        assertTrue(picker.good(seen, drift, 0, origin).size < 4)
        val chosen = picker.choose(seen, drift, 0, origin)
        assertEquals(4, chosen.size)
        assertEquals(chosen.sorted(), chosen)
    }

    @Test fun cameraClockIsMovedOntoTheGyroscopes() {
        val jolt = motion(2000) { t -> if (t in 181..185) .5f else if (t in 186..190) -.5f else 0f }
        val seen = frames(6).map { it.copy(timestampNs = it.timestampNs - 70_000 * ms) }
        val good = MfsrFramePicker(6, strict = true, optics).good(seen, jolt, 70_000 * ms, jolt.at(90 * ms, 3000f))
        assertEquals(seen - seen[2], good)
    }

    @Test fun spacedFramesGetTheTimeTheyNeed() {
        val picker = MfsrFramePicker(16, strict = false, optics, spacingMs = 250)
        assertTrue(picker.deadlineMs(10 * ms) >= 16 * 250)
        // Camera frames come every 33 ms: one more may pass before each is taken.
        assertTrue(picker.deadlineMs(10 * ms) >= 16 * (250 + 33))
    }

    @Test fun withoutAGyroscopeEveryFrameCounts() {
        val seen = frames(6)
        assertEquals(seen.map { it.timestampNs }, MfsrFramePicker(6, strict = true, optics).choose(seen, MotionPath(), 0, null))
    }

    @Test fun waitsAreBounded() {
        val strict = MfsrFramePicker(12, strict = true, optics)
        assertEquals(24, strict.attempts)
        assertEquals(4960, strict.deadlineMs(125 * ms))
        assertEquals(28, MfsrFramePicker(30, strict = true, optics).attempts)
        assertEquals(12, MfsrFramePicker(12, strict = false, optics).attempts)
    }
}

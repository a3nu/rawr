package com.rawr.camera.model

import com.rawr.camera.integration.StandardExposureGrid
import com.rawr.camera.ui.detentScrub
import kotlin.math.roundToLong
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class ManualExposureStepTest {
    private fun shutterCapability(): DiscreteExposureCapability {
        val grid = StandardExposureGrid.shutter(125_000L, 8_000_000_000L,
            listOf(125_000L, 100_000_000L, 125_000_000L, 198_425_131L, 250_000_000L, 8_000_000_000L))
        return DiscreteExposureCapability(
            grid.values.map { ExposureCandidate("ss:$it", ExposureFormat.formatShutterNs(it)) },
            setOf("ss:125000000", "ss:250000000"), "ss:198425131",
            setOf("ss:125000000", "ss:250000000"), grid.choices
        )
    }

    @Test fun thirdStopIsoUsesTheConventionalValuesExactly() {
        val grid = StandardExposureGrid.iso(50, 25600, listOf(50, 137, 25600))
        val expected = listOf(50, 64, 80, 100, 125, 160, 200, 250, 320, 400, 500, 640, 800,
            1000, 1250, 1600, 2000, 2500, 3200, 4000, 5000, 6400, 8000, 10000, 12800, 16000, 20000, 25600)
        assertEquals(expected, grid.values.filter { "iso:$it" in grid.choices.thirdIds })
        assertTrue("iso:137" in grid.choices.defaultIds)
        assertFalse("iso:137" in grid.choices.thirdIds)
    }

    @Test fun thirdStopShutterMatchesTheRequestedRange() {
        val cap = shutterCapability()
        val expected = listOf("1/8000", "1/6400", "1/5000", "1/4000", "1/3200", "1/2500",
            "1/2000", "1/1600", "1/1250", "1/1000", "1/800", "1/640", "1/500", "1/400", "1/320",
            "1/250", "1/200", "1/160", "1/125", "1/100", "1/80", "1/60", "1/50", "1/40", "1/30",
            "1/25", "1/20", "1/15", "1/13", "1/10", "1/8", "1/6", "1/5", "1/4", "1/3", "1/2.5",
            "1/2", "0.6s", "0.8s", "1s", "1.3s", "1.6s", "2s", "2.5s", "3.2s", "4s", "5s", "6s", "8s")
        assertEquals(expected, cap.candidates.filter { it.id in cap.manualChoices!!.thirdIds }
            .map { cap.adjustmentLabel(it.id, ManualExposureStep.Third) })
    }

    @Test fun halfAndFullStopsUseStandardValues() {
        val grid = StandardExposureGrid.iso(100, 400, listOf(100, 137, 400))
        assertEquals(listOf(100, 140, 200, 280, 400), grid.values.filter { "iso:$it" in grid.choices.halfIds })
        assertEquals(listOf(100, 200, 400), grid.values.filter { "iso:$it" in grid.choices.fullIds })
        val cap = shutterCapability()
        val ns = (1e9 / 15).roundToLong()
        assertTrue("ss:$ns" in cap.manualChoices!!.fullIds)
        assertTrue("ss:166666667" in cap.manualChoices.halfIds)
        assertFalse("ss:200000000" in cap.manualChoices.fullIds)
    }

    @Test fun offGridValueOnlyMovesOnAdjustmentAndInThatDirection() {
        val cap = shutterCapability()
        val oldId = "ss:198425131"
        val index = cap.indexOf(oldId)
        assertEquals(oldId, cap.initialCandidateId)
        for (step in ManualExposureStep.entries) {
            assertEquals(index, cap.adjustmentIndex(index, 0, step))
            assertTrue(cap.indexOf(oldId) >= 0)
        }
        assertEquals("ss:125000000", cap.candidates[cap.adjustmentIndex(index, -1, ManualExposureStep.Full)].id)
        assertEquals("ss:250000000", cap.candidates[cap.adjustmentIndex(index, 1, ManualExposureStep.Full)].id)
        assertEquals("ss:166666667", cap.candidates[cap.adjustmentIndex(index, -1, ManualExposureStep.Half)].id)
        assertEquals("ss:200000000", cap.candidates[cap.adjustmentIndex(index, 1, ManualExposureStep.Third)].id)
        assertEquals("ss:125000000", cap.candidates[cap.adjustmentIndex(index, -1, ManualExposureStep.Default)].id)
        // A full-step gesture advances one standard detent, not all the tiny candidates in between.
        val result = detentScrub(index, 0f, 10f, cap.candidates.lastIndex, 10f, 10f,
            magnetic = false, isAnchor = { false },
            nextIndex = { from, direction -> cap.adjustmentIndex(from, direction, ManualExposureStep.Full) }
        ) { _, _ -> }
        assertEquals("ss:250000000", cap.candidates[result.index].id)
    }

    @Test fun nonStandardDeviceBoundsAreAlwaysReachable() {
        val grid = StandardExposureGrid.iso(72, 530, listOf(72, 137, 530))
        for (step in ManualExposureStep.entries) {
            assertTrue("iso:72" in grid.choices.ids(step))
            assertTrue("iso:530" in grid.choices.ids(step))
            assertFalse("iso:64" in grid.choices.ids(step))
        }
        val cap = DiscreteExposureCapability(grid.values.map { ExposureCandidate("iso:$it", "$it") },
            emptySet(), "iso:137", manualChoices = grid.choices)
        assertEquals(0, cap.adjustmentIndex(0, -1, ManualExposureStep.Full))
        assertEquals(cap.candidates.lastIndex, cap.adjustmentIndex(cap.candidates.lastIndex, 1, ManualExposureStep.Full))
        assertEquals("iso:72", cap.candidates[cap.adjustmentIndex(cap.indexOf("iso:100"), -1, ManualExposureStep.Full)].id)
    }

    @Test fun evAndVideoAnglesKeepOriginalDetents() {
        val cap = DiscreteExposureCapability(listOf(ExposureCandidate("a","A"), ExposureCandidate("b","B")), emptySet(), "a")
        for (step in ManualExposureStep.entries) {
            assertFalse(cap.usesStandardSteps(step))
            assertEquals(1, cap.adjustmentIndex(0, 1, step))
        }
    }

    @Test fun firstStandardStepUsesActualAutoValueNotItsNearestCandidate() {
        val grid = StandardExposureGrid.iso(50, 400, listOf(50, 100, 122, 126, 400))
        val cap = DiscreteExposureCapability(grid.values.map { ExposureCandidate("iso:$it", "$it") },
            emptySet(), "iso:125", manualChoices = grid.choices)
        fun first(raw: Long, direction: Int, step: ManualExposureStep): String {
            val seed = cap.directionalSeedIndex(raw, direction, cap.initialCandidate.let { cap.indexOf(it.id) }, step)
            return cap.candidates[cap.adjustmentIndex(seed, direction, step)].id
        }
        assertEquals("iso:125", first(124, 1, ManualExposureStep.Third))
        assertEquals("iso:125", first(126, -1, ManualExposureStep.Third))
        assertEquals("iso:160", first(125, 1, ManualExposureStep.Third))
        assertEquals("iso:100", first(125, -1, ManualExposureStep.Third))
        assertEquals("iso:140", first(139, 1, ManualExposureStep.Half))
        assertEquals("iso:200", first(199, 1, ManualExposureStep.Full))
        assertEquals(cap.indexOf("iso:125"), cap.directionalSeedIndex(124, 1, cap.indexOf("iso:125"), ManualExposureStep.Default))
        val ss = shutterCapability()
        val seed = ss.directionalSeedIndex(399_000_000L, 1, ss.indexOf("ss:400000000"), ManualExposureStep.Third)
        assertEquals("ss:400000000", ss.candidates[ss.adjustmentIndex(seed, 1, ManualExposureStep.Third)].id)
    }

    @Test fun standardSlowShuttersDisplayConsistentlyInTelemetry() {
        assertEquals("1/2.5", ExposureFormat.formatShutterNs(400_000_000L))
        assertEquals("1/2", ExposureFormat.formatShutterNs(500_000_000L))
        assertEquals("1/3", ExposureFormat.formatShutterNs(333_333_333L))
        assertEquals("1/5", ExposureFormat.formatShutterNs(200_000_000L))
    }
}

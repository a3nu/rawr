package com.rawr.camera.settings.model

import com.rawr.camera.settings.preferences.LensProfileCodec
import java.io.File
import org.json.JSONObject
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class MfsrTest {
    private fun bundled(id: String): List<LensProfile> =
        LensProfileCodec.decode(File("src/main/cpp/camera/profiles/$id.json").readText()).orEmpty()

    private fun runsOn(id: String): List<String> = bundled(id).let { all -> all.filter { mfsrRunsOn(it, all, all) }.map { it.name } }

    @Test fun builtInLensesThatRunIt() {
        // In-sensor zoom, and lenses with no 48/50 MP output.
        assertEquals(listOf("2x", "6x", "20x"), runsOn("oppo_x9u_50mp_hybrid"))
        assertEquals(listOf("2x", "6x", "20x"), runsOn("oppo_x9u_50mp_native_raw"))
        assertEquals(emptyList(), runsOn("oppo_x9u_50mp_remosaiced"))
        assertEquals(emptyList(), runsOn("oppo_x9u_200mp"))
        assertEquals(listOf("0.6x", "2x", "3x", "5.7x", "6x", "12x"), runsOn("oppo_x8u"))
        assertEquals(listOf("uw", "f"), runsOn("vivo_s50_pro_mini"))
        assertEquals(listOf("SELF"), runsOn("vivo_x200_ultra"))
        assertEquals(listOf("UW", "1x", "3.5x"), runsOn("vivo_x300_pro"))
        assertEquals(listOf("Z170", "Z340"), runsOn("vivo_x300_ultra"))
        assertEquals(listOf("46mm ISZ", "200mm ISZ", "380mm ISZ"), runsOn("xiaomi_15_ultra"))
        assertEquals(listOf("1x ISZ", "3.2x ISZ", "4.3x ISZ", "Front Normal"), runsOn("xiaomi_17_ultra"))
    }

    @Test fun savedCopiesWithoutTheFlagFollowTheBuiltInLens() {
        val builtIn = bundled("oppo_x9u_50mp_hybrid")
        val saved = builtIn.map { it.copy(image = it.image.copy(superResolution = null)) }
        assertEquals(listOf("2x", "6x", "20x"), saved.filter { mfsrRunsOn(it, saved, builtIn) }.map { it.name })
        // The user's own choice wins.
        val chosen = saved.map { it.copy(image = it.image.copy(superResolution = it.name == "3x")) }
        assertEquals(listOf("3x"), chosen.filter { mfsrRunsOn(it, chosen, builtIn) }.map { it.name })
    }

    @Test fun lensFlagSurvivesTheProfileFile() {
        for (flag in listOf(null, true, false)) {
            val lens = bundled("vivo_x300_pro").first().let { it.copy(image = it.image.copy(superResolution = flag)) }
            val text = LensProfileCodec.encode(listOf(lens))
            assertEquals(flag, LensProfileCodec.decode(text)!!.single().image.superResolution)
        }
    }

    @Test fun otherLensesGetRextureForTheShotOnly() {
        val lenses = bundled("oppo_x9u_50mp_hybrid")
        val values = SettingsCatalog.initialState().values.copy(experimentalMultiframeEnabled = true,
            multiframeTuning = MultiframeTuning(mergeAlgorithm = MultiframeMergeAlgorithm.Mfsr))
        val zoom = values.copy(lastLensId = "2x")
        assertTrue(zoom.mfsrActive(lenses))
        assertEquals(zoom, zoom.withMergeForLens(lenses))
        val wide = values.copy(lastLensId = "H1x")
        assertFalse(wide.mfsrActive(lenses))
        assertEquals(MultiframeMergeAlgorithm.Rexture, wide.withMergeForLens(lenses).multiframeTuning.mergeAlgorithm)
        assertEquals(wide.multiframeTuning.maxFrames, wide.withMergeForLens(lenses).multiframeTuning.maxFrames)
        // The lens on screen decides, not a saved choice that is missing, stale or behind.
        for (saved in listOf(null, "gone", "H1x"))
            assertTrue(values.copy(lastLensId = saved).withMergeForLens(lenses, "2x").mfsrSelected)
        assertFalse(zoom.withMergeForLens(lenses, "H1x").mfsrSelected)
        assertTrue(zoom.withMergeForLens(lenses, "").mfsrSelected)
        val off = zoom.copy(experimentalMultiframeEnabled = false)
        assertFalse(off.mfsrActive(lenses))
    }

    @Test fun autoFrameCountFollowsNoiseMovementAndMemory() {
        val bright = MfsrScene(noiseSigma = .003f, movementPx = 2f)
        assertEquals(listOf(6, 8, 12), MfsrScale.entries.map { mfsrAutoFrames(it, bright) })
        assertEquals(16, mfsrAutoFrames(MfsrScale.X15, bright.copy(noiseSigma = .012f)))
        assertEquals(30, mfsrAutoFrames(MfsrScale.X15, bright.copy(noiseSigma = .05f)))
        // A steady hand needs more frames for the same positions, a tripod gains nothing from more.
        assertEquals(16, mfsrAutoFrames(MfsrScale.X15, bright.copy(movementPx = .25f)))
        assertEquals(20, mfsrAutoFrames(MfsrScale.X2, bright.copy(movementPx = .1f)))
        assertEquals(8, mfsrAutoFrames(MfsrScale.X15, bright.copy(movementPx = 0f)))
        assertEquals(5, mfsrAutoFrames(MfsrScale.X2, bright.copy(memoryFrames = 5)))
        assertEquals(12, mfsrAutoFrames(MfsrScale.X15, MfsrScene()))
    }

    @Test fun blurAndRemoveTakeTheirOwnFramesAfterThePress() {
        val bright = MfsrScene(noiseSigma = .003f, movementPx = 2f)
        assertEquals(listOf(8, 28, 16), MfsrMotion.entries.map { mfsrAutoFrames(MfsrScale.X15, bright, it) })
        assertEquals(5, mfsrAutoFrames(MfsrScale.X2, bright.copy(memoryFrames = 5), MfsrMotion.Blur))
        assertEquals(listOf(false, true, true), MfsrMotion.entries.map { MfsrSettings(motion = it).collectsAfterPress })
        // Passers-by are outvoted only when the frames span seconds.
        assertTrue(MfsrMotion.Remove.let { it.leastFrames * it.spacingMs } >= 4000)
    }

}

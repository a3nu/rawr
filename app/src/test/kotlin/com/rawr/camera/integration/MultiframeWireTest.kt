package com.rawr.camera.integration

import com.rawr.camera.settings.model.MfsrMotion
import com.rawr.camera.settings.model.MfsrScale
import com.rawr.camera.settings.model.MfsrSettings
import com.rawr.camera.settings.model.MultiframeMergeAlgorithm
import com.rawr.camera.settings.model.MultiframeTuning
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals

/** The engine's multiframe_wire_test reads the same file, so neither side can change alone. */
class MultiframeWireTest {
    private val expected = File("../tests/fixtures/multiframe_wire.txt").readLines()
        .filter { it.isNotBlank() && !it.startsWith("#") }
        .associate { line -> line.split(" ").let { it[0] to it.drop(1).map(String::toFloat) } }

    private fun tuning(algorithm: MultiframeMergeAlgorithm) = MultiframeTuning(mergeAlgorithm = algorithm)

    @Test fun sendsWhatTheEngineReads() {
        assertEquals(expected["mfsr_2x_strict"], multiframeWireValues(tuning(MultiframeMergeAlgorithm.Mfsr),
            MfsrSettings(scale = MfsrScale.X2, motion = MfsrMotion.Remove, strict = true), chromaDenoise = true, detailRestore = false,
            rextureFullStep = false, cpuAlign = 0, narrowSearch = false, halfPyramid = false, fitMotionCheck = false).toList())
        assertEquals(expected["hdrplus"], multiframeWireValues(tuning(MultiframeMergeAlgorithm.HdrPlusQuality),
            MfsrSettings(), chromaDenoise = false, detailRestore = true, rextureFullStep = false, cpuAlign = 1,
            narrowSearch = false, halfPyramid = false, fitMotionCheck = false).toList())
        assertEquals(expected["rexture_all"], multiframeWireValues(tuning(MultiframeMergeAlgorithm.Rexture),
            MfsrSettings(), chromaDenoise = true, detailRestore = true, rextureFullStep = true, cpuAlign = 2,
            narrowSearch = true, halfPyramid = true, fitMotionCheck = true).toList())
    }
}

package com.rawr.camera.integration

import com.rawr.camera.settings.model.LensProfile
import com.rawr.camera.settings.model.LensSensorLayout
import com.rawr.camera.settings.model.PhotoStreamSettings
import com.rawr.camera.settings.model.RawStreamChoice
import kotlin.test.Test
import kotlin.test.assertNull
import kotlin.test.assertNotNull
import kotlin.test.assertEquals

class CalibrationEligibilityTest {
    private val base = LensProfile("1x", "2")
    private val high = PhotoStreamSettings(RawStreamChoice(width = 8160, height = 6128))
    private fun lens(layout: LensSensorLayout, photo: PhotoStreamSettings? = null): LensProfile =
        base.copy(image = base.image.copy(sensorLayout = layout), streams = base.streams.copy(photo = photo))

    @Test fun effectivePhotoStreamCfaTakesPriority() {
        assertNull(calibrationRestriction(lens(LensSensorLayout())))
        assertNotNull(calibrationRestriction(lens(LensSensorLayout(block = 2))))
        assertNotNull(calibrationRestriction(lens(LensSensorLayout(block = 4))))
        assertEquals(CalibrationRestriction.BlockCfa, calibrationRestriction(lens(LensSensorLayout(photoBlock = 2), high)))
        assertNotNull(calibrationRestriction(lens(LensSensorLayout(photoBlock = 4), high)))
        assertNull(calibrationRestriction(lens(LensSensorLayout(block = 2, photoBlock = 1), high)))
        assertNull(calibrationRestriction(lens(LensSensorLayout(photoBlock = 2))))
    }

    @Test fun fullBayerGeometryAndFrameLimitAreChecked() {
        assertNull(calibrationRestriction(lens(LensSensorLayout(photoOutput = "half")))) // no photo stream
        for (output in listOf("reduced", "reduced25", "half")) {
            assertEquals(CalibrationRestriction.Reduced, calibrationRestriction(lens(LensSensorLayout(photoOutput = output), high)))
        }
        assertNotNull(calibrationRestriction(lens(LensSensorLayout(photoPhaseFit = true), high)))
        val ultra = high.copy(choice = RawStreamChoice(width = 16320, height = 12256))
        assertEquals(CalibrationRestriction.Resolution, calibrationRestriction(lens(LensSensorLayout(), ultra)))
        for (limit in 1..3)
            assertEquals(CalibrationRestriction.FrameLimit, calibrationRestriction(lens(LensSensorLayout(), high.copy(mergeFrameLimit = limit))))
        for (limit in listOf(0, 4, 6, 30))
            assertNull(calibrationRestriction(lens(LensSensorLayout(), high.copy(mergeFrameLimit = limit))))
        assertNull(calibrationRestriction(base)) // unknown negotiated size: checked natively at capture
    }
}

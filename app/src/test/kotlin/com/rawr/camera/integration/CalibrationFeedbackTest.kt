package com.rawr.camera.integration

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class CalibrationFeedbackTest {
    @Test fun successIsTemporaryAndReportsSavedSites() {
        val result = calibrationFeedback("result=ok frames=6 votes=49032 sites=817", "H1x", true)
        assertEquals("Calibration successful", result.title)
        assertEquals("817 defect sites saved", result.detail)
        assertEquals(3000L, result.durationMs)
    }

    @Test fun rejectionExplainsWhyAndPreservesExistingMaps() {
        val dark = calibrationFeedback("result=rejected reason=lens_not_dark_or_levels_invalid", "H1x", true)
        assertEquals("Calibration rejected", dark.title)
        assertTrue(dark.detail.contains("Lens not fully covered"))
        assertTrue(dark.detail.contains("Saved maps unchanged"))
        assertEquals(5000L, dark.durationMs)
        val wrong = calibrationFeedback("result=rejected reason=wrong_lens", "H1x", true)
        assertTrue(wrong.detail.contains("H1x"))
        assertEquals(5000L, wrong.durationMs)
        val settings = calibrationFeedback("Rejected: calibration_requires_flash_bracket_quad_off", "H1x", true)
        assertTrue(settings.detail.contains("Turn off flash"))
        assertEquals(5000L, settings.durationMs)
        val unsupported = calibrationFeedback("Rejected: unsupported_route_or_frame_metadata", "H1x", true)
        assertTrue(unsupported.detail.contains("not supported"))
        assertEquals(5000L, unsupported.durationMs)
    }

    @Test fun unsupportedLayoutIsExplainedAndTemporary() {
        val reasons = mapOf(
            "calibration_requires_bayer" to "Native Quad",
            "calibration_requires_unreduced_bayer" to "unreduced Bayer",
            "calibration_resolution_limit" to "56 MP",
            "calibration_profile_frame_limit" to "four RAW frames"
        )
        for ((reason, detail) in reasons) {
            val result = calibrationFeedback("Rejected: $reason", "H1x", true)
            assertEquals("Calibration unavailable", result.title)
            assertTrue(result.detail.contains(detail))
            assertTrue(result.detail.contains("Saved maps unchanged"))
            assertEquals(5000L, result.durationMs)
        }
    }

    @Test fun progressStaysOnlyDuringArmedOrRunningAttempt() {
        val armed = "Armed: cover lens and press shutter once for six RAW samples"
        assertEquals(0L, calibrationFeedback(armed, "H1x", false).durationMs)
        assertEquals("Calibrating hot pixels", calibrationFeedback(armed, "H1x", true).title)
        assertEquals(0L, calibrationFeedback("Measuring dark frames", "H1x", true).durationMs)
        assertEquals(5000L, calibrationFeedback("Calibration expired; arm again", "H1x", false).durationMs)
    }
}

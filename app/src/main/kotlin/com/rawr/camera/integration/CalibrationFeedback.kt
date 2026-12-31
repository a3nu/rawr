package com.rawr.camera.integration

/** Transient, nonce-scoped UI messages; the native log remains diagnostic. */
internal data class CalibrationFeedback(val title: String, val detail: String, val durationMs: Long = 0L)

internal fun calibrationFeedback(status: String, lens: String, pressed: Boolean): CalibrationFeedback {
    val savedUnchanged = "Saved maps unchanged."
    return when {
        status.startsWith("result=ok ") -> {
            val sites = Regex("\\bsites=(\\d+)").find(status)?.groupValues?.get(1)
            CalibrationFeedback("Calibration successful", sites?.let { "$it defect sites saved" } ?: "Map saved", 3000)
        }
        status.startsWith("Armed") && !pressed ->
            CalibrationFeedback("Calibration armed · $lens", "Cover this lens completely, then press the shutter once.")
        status.startsWith("Armed") || status == "Measuring dark frames" ->
            CalibrationFeedback("Calibrating hot pixels", "Collecting up to six RAW frames. Keep the lens covered.")
        status.contains("lens_not_dark_or_levels_invalid") ->
            CalibrationFeedback("Calibration rejected", "Lens not fully covered or RAW levels invalid. $savedUnchanged", 5000)
        status.contains("wrong_lens") ->
            CalibrationFeedback("Calibration rejected", "Wrong lens selected. Calibrate $lens instead. $savedUnchanged", 5000)
        status.contains("calibration_requires_bayer") ->
            CalibrationFeedback("Calibration unavailable", "Native Quad and other block CFA layouts are not supported. $savedUnchanged", 5000)
        status.contains("calibration_requires_unreduced_bayer") ->
            CalibrationFeedback("Calibration unavailable", "Requires unreduced Bayer RAW without per-position correction. $savedUnchanged", 5000)
        status.contains("calibration_resolution_limit") ->
            CalibrationFeedback("Calibration unavailable", "RAW streams above 56 MP are not supported. $savedUnchanged", 5000)
        status.contains("calibration_profile_frame_limit") ->
            CalibrationFeedback("Calibration unavailable", "This lens cannot acquire four RAW frames. $savedUnchanged", 5000)
        status.contains("four compatible RAW frames") || status.contains("need_at_least_four_frames") ->
            CalibrationFeedback("Calibration rejected", "At least four compatible RAW frames are needed. $savedUnchanged", 5000)
        status.contains("calibration_requires_flash_bracket_quad_off") ->
            CalibrationFeedback("Calibration rejected", "Turn off flash, bracket and Quad Merge. $savedUnchanged", 5000)
        status.contains("unsupported_route_or_frame_metadata") || status.contains("route_validation_failed") ->
            CalibrationFeedback("Calibration rejected", "This RAW configuration is not supported, or flash was active. $savedUnchanged", 5000)
        status.contains("Capture not accepted") ->
            CalibrationFeedback("Calibration not run", "Capture could not start. $savedUnchanged", 5000)
        status.contains("expired") ->
            CalibrationFeedback("Calibration expired", "Arm calibration again in the lens profile. $savedUnchanged", 5000)
        status == "Cancelled" ->
            CalibrationFeedback("Calibration cancelled", savedUnchanged, 3000)
        status.contains("save_failed") ->
            CalibrationFeedback("Calibration not saved", "Unable to save the map. $savedUnchanged", 5000)
        else ->
            CalibrationFeedback("Calibration unsuccessful", "Unable to measure or read the dark frames. $savedUnchanged", 5000)
    }
}

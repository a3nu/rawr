package com.rawr.camera.integration

import com.rawr.camera.settings.model.LensProfile

internal enum class CalibrationRestriction(val summary: String, val explanation: String) {
    BlockCfa("Unavailable · Non-Bayer RAW",
        "Calibration requires Bayer RAW. Native Quad and other block CFA layouts are not supported yet."),
    Reduced("Unavailable · Reduced or phase-fit RAW",
        "Calibration requires unreduced Bayer RAW without per-position correction."),
    Resolution("Unavailable · Above 56 MP",
        "Calibration is limited to RAW streams up to 56 MP."),
    FrameLimit("Unavailable · Fewer than 4 frames",
        "This lens cannot acquire the four RAW frames required for calibration.")
}

/** A null result means the lens may be calibrated, not that its future RAW frames are guaranteed compatible. */
internal fun calibrationRestriction(lens: LensProfile): CalibrationRestriction? {
    val photo = lens.streams.photo
    val layout = lens.image.sensorLayout
    val block = if (photo == null) layout.block else layout.photoBlock
    val choice = photo?.choice ?: lens.streams.raw.choice
    return when {
        block != 1 -> CalibrationRestriction.BlockCfa
        photo != null && (layout.photoOutput != "full" || layout.photoPhaseFit) -> CalibrationRestriction.Reduced
        !choice.isLargest && choice.width.toLong() * choice.height > 56_000_000L -> CalibrationRestriction.Resolution
        photo != null && photo.mergeFrameLimit in 1..3 -> CalibrationRestriction.FrameLimit
        else -> null
    }
}

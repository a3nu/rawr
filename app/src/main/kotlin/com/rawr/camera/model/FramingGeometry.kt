package com.rawr.camera.model

import com.rawr.camera.settings.model.COMPOSITION_FACTOR_RANGE

/** Continuous image-relative coordinates, in the same orientation as the input dimensions. */
internal data class NormalizedFramingRect(val left: Double, val top: Double, val right: Double, val bottom: Double)

/** Mirror of encoding/FramingGeometry.h. Rotate/project this rectangle separately for the preview. */
internal fun normalizedFramingRect(width: Int, height: Int, aspectNum: Int, aspectDen: Int,
                                   factor100: Int): NormalizedFramingRect {
    if (width <= 0 || height <= 0) return NormalizedFramingRect(0.0, 0.0, 1.0, 1.0)
    val native = width.toDouble() / height
    val aspect = if (aspectNum > 0 && aspectDen > 0) aspectNum.toDouble() / aspectDen else native
    val factor = (if (factor100 in COMPOSITION_FACTOR_RANGE) factor100 else 100) / 100.0
    val w = minOf(1.0, aspect / native) / factor
    val h = minOf(1.0, native / aspect) / factor
    return NormalizedFramingRect((1.0-w)/2, (1.0-h)/2, (1.0+w)/2, (1.0+h)/2)
}

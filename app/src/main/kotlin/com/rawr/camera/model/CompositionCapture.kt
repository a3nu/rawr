package com.rawr.camera.model

import com.rawr.camera.settings.model.CompositionCrop
import com.rawr.camera.settings.model.CompositionFraming
import com.rawr.camera.settings.model.CompositionPreset
import com.rawr.camera.settings.model.LensProfile

/** The guide is available when at least one requested photo output follows it. */
internal fun CaptureUiState.compositionAvailable(): Boolean {
    val format = CaptureOutputFormat.from(dngEnabled, jpegEnabled, capabilities.dngOnly)
    return captureMode == CaptureMode.Photo && (format.dng || (format.jpeg && jpegCompositionCrop))
}

internal fun CompositionCrop.availablePresets(): List<CompositionPreset> =
    if (enabled && problems().isEmpty()) presets.filter { it.enabled } else emptyList()

internal fun CaptureUiState.compositionPreset(lensId: String, config: CompositionCrop?): CompositionPreset? =
    if (compositionAvailable()) compositionSelections[lensId]?.takeIf { it in config?.availablePresets().orEmpty() }
    else null

internal fun CaptureUiState.cycleComposition(lensId: String, config: CompositionCrop): CaptureUiState {
    if (!compositionAvailable() || selectedLensId != lensId) return this
    val presets = config.availablePresets()
    if (presets.isEmpty()) return this
    val index = compositionPreset(lensId, config)?.let(presets::indexOf) ?: -1
    val next = presets.getOrNull(index + 1)
    return copy(compositionSelections = if (next == null) compositionSelections - lensId
        else compositionSelections + (lensId to next))
}

/** Single photo framing intent; aspect works even on a lens with no focal-length presets. */
internal fun CaptureUiState.compositionFraming(lensId: String, config: CompositionCrop?): CompositionFraming =
    if (compositionAvailable()) CompositionFraming(
        compositionPreset(lensId, config)?.factor100 ?: 100, globalCompositionAspects.active)
    else CompositionFraming()

/** This framing, no wider than a merge that keeps only the centre at [factor100]. */
internal fun CompositionFraming.within(factor100: Int): CompositionFraming =
    if (factor100 > this.factor100) copy(factor100 = factor100) else this

/** Same fit as the portrait photo surface, with centre margins expressed as fractions. */
internal data class CompositionBounds(val left: Float, val top: Float, val right: Float, val bottom: Float) {
    val width: Float get() = right - left
    val height: Float get() = bottom - top
}

internal fun compositionBounds(width: Float, height: Float, rawWidth: Int, rawHeight: Int, factor: Double): CompositionBounds {
    val aspect = if (rawWidth > 0 && rawHeight > 0) {
        minOf(rawWidth, rawHeight).toFloat() / maxOf(rawWidth, rawHeight)
    } else .75f
    val fitWidth = minOf(width, height * aspect)
    val fitHeight = minOf(height, width / aspect)
    val halfWidth = (fitWidth / factor / 2).toFloat()
    val halfHeight = (fitHeight / factor / 2).toFloat()
    return CompositionBounds(width / 2 - halfWidth, height / 2 - halfHeight,
        width / 2 + halfWidth, height / 2 + halfHeight)
}

/** Map the shared sensor-landscape rectangle into the portrait-oriented preview surface.
 * Centre crops are symmetric, so either 90-degree rotation gives the same bounds.
 */
internal fun compositionBounds(width: Float, height: Float, rawWidth: Int, rawHeight: Int,
                               framing: CompositionFraming): CompositionBounds {
    val full = compositionBounds(width, height, rawWidth, rawHeight, 1.0)
    val sensorWidth = if (rawWidth > 0 && rawHeight > 0) maxOf(rawWidth, rawHeight) else 4
    val sensorHeight = if (rawWidth > 0 && rawHeight > 0) minOf(rawWidth, rawHeight) else 3
    val rect = normalizedFramingRect(sensorWidth, sensorHeight, framing.aspect.num, framing.aspect.den, framing.factor100)
    return CompositionBounds(
        full.left + (full.width * rect.top).toFloat(),
        full.top + (full.height * rect.left).toFloat(),
        full.left + (full.width * rect.bottom).toFloat(),
        full.top + (full.height * rect.right).toFloat())
}


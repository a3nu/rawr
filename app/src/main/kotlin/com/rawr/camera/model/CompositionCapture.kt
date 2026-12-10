package com.rawr.camera.model

import com.rawr.camera.settings.model.CompositionCrop
import com.rawr.camera.settings.model.CompositionPreset
import com.rawr.camera.settings.model.LensProfile

/** The guide is available when at least one requested photo output follows it. */
internal fun CaptureUiState.compositionAvailable(): Boolean {
    val format = CaptureOutputFormat.from(dngEnabled, jpegEnabled, capabilities.dngOnly)
    return captureMode == CaptureMode.Photo && (format.dng || (format.jpeg && jpegCompositionCrop))
}

internal fun CompositionCrop.availablePresets(): List<CompositionPreset> =
    if (enabled && problems().isEmpty()) presets else emptyList()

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


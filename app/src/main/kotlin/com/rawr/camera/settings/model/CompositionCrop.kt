package com.rawr.camera.settings.model

/** Preset factors in hundredths. Keep in sync with encoding/CompositionFactor.h; 100 is native. */
internal val COMPOSITION_FACTOR_RANGE = 105..200
internal val compositionFactorRangeLabel: String
    get() = "${formatCompositionFactor(COMPOSITION_FACTOR_RANGE.first)}–${formatCompositionFactor(COMPOSITION_FACTOR_RANGE.last)}"

/** Non-destructive composition only. Factors are exact hundredths; 100 is native. */
data class CompositionPreset(
    val factor100: Int = 150,
    val label: String = "",
    val enabled: Boolean = true
) {
    val factor: Double get() = factor100 / 100.0
    val margin: Double get() = (1.0 - 1.0 / factor) / 2.0
}

enum class FramelineStyle { None, Solid, Dotted, Dashed, Corners, Classic, Ticks, Hybrid }
enum class FramelineColour { White, Black, Yellow, Green, Red, Blue }
enum class FramelineThickness { Thin, Medium, Thick }

/** Global visual preferences, shared by all lenses and crop presets. */
data class CompositionAppearance(
    val style: FramelineStyle = FramelineStyle.Dotted,
    val colour: FramelineColour = FramelineColour.White,
    val thickness: FramelineThickness = FramelineThickness.Thin,
    val dimPercent: Int = 25
) {
    /** A crop must retain a visible boundary even when framelines are hidden. */
    val dimmingOptions: IntProgression
        get() = (if (style == FramelineStyle.None) 15 else 0)..100 step 5

    fun sanitized(): CompositionAppearance = copy(
        dimPercent = (dimPercent.takeIf { it in 0..100 && it % 5 == 0 } ?: 25)
            .coerceAtLeast(dimmingOptions.first)
    )
}

data class CompositionCrop(
    val enabled: Boolean = false,
    val presets: List<CompositionPreset> = emptyList()
) {
    fun problems(): List<String> = buildList {
        if (presets.size > 3) add("At most three composition presets are supported")
        if (enabled && presets.isEmpty()) add("Add a composition preset or disable composition crops")
        if (presets.distinctBy { it.factor100 }.size != presets.size)
            add("Composition crop factors must be unique")
        presets.forEachIndexed { index, p ->
            if (p.factor100 !in COMPOSITION_FACTOR_RANGE) add("Preset ${index + 1}: factor must be $compositionFactorRangeLabel")
            if (p.label.isBlank() || p.label.length > 12) add("Preset ${index + 1}: label must be 1–12 characters")
        }
    }
}

/** Match saved selections by lens ID and exact preset, never by a stale list index. */
internal fun SettingsValues.validCompositionSelections(
    selections: Map<String, CompositionPreset>, deviceDefaults: List<LensProfile>
): Map<String, CompositionPreset> {
    val lenses = effectiveLensProfiles(deviceDefaults).filter { it.enabled }.associateBy { it.name }
    return selections.filter { (id, preset) ->
        val crop = lenses[id]?.image?.compositionCrop
        crop != null && crop.enabled && crop.problems().isEmpty() && preset.enabled && preset in crop.presets
    }
}

/** Reject more than two decimal places rather than rounding a user's input. */
internal fun parseCompositionFactor(text: String): Int? {
    val parts = text.trim().split('.')
    if (parts.size !in 1..2 || parts[0] !in listOf("1", "2")) return null
    val fraction = parts.getOrElse(1) { "" }
    if (fraction.length > 2 || fraction.any { it !in '0'..'9' }) return null
    return (parts[0].toInt() * 100 + fraction.padEnd(2, '0').toInt()).takeIf { it in COMPOSITION_FACTOR_RANGE }
}

internal fun formatCompositionFactor(factor100: Int): String =
    "${factor100 / 100}.${(factor100 % 100).toString().padStart(2, '0')}"

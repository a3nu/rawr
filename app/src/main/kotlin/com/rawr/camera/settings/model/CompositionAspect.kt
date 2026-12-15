package com.rawr.camera.settings.model

/** Stable IDs for global settings storage; independent of upstream photo aspect controls. */
enum class CompositionAspectChoice(val id: String, val label: String, val width: Int, val height: Int) {
    Native("native", "Native (sensor)", 0, 0),
    FourThree("4:3", "4:3", 4, 3),
    ThreeTwo("3:2", "3:2", 3, 2),
    FiveFour("5:4", "5:4", 5, 4),
    Square("1:1", "1:1", 1, 1),
    SixteenNine("16:9", "16:9", 16, 9),
    Scope("2.39", "2.39:1", 239, 100),
    XPan("xpan", "XPan (65:24)", 65, 24),
    Custom("custom", "Custom", 0, 0);

    companion object {
        fun fromId(id: String?): CompositionAspectChoice = entries.firstOrNull { it.id == id } ?: Native
    }
}

/** W:H is sensor-landscape intent, independent of the phone's current posture. */
data class CompositionAspect(
    val choice: CompositionAspectChoice = CompositionAspectChoice.Native,
    val customWidth: Int = 4,
    val customHeight: Int = 3,
    val enabled: Boolean = true
) {
    val isNative: Boolean get() = choice == CompositionAspectChoice.Native
    val isValid: Boolean get() = choice != CompositionAspectChoice.Custom ||
        (customWidth in 1..10000 && customHeight in 1..10000 &&
            customWidth.toLong() <= 10L * customHeight && customHeight.toLong() <= 10L * customWidth)

    // Invalid edits must never escape into native capture; the editor can show an error.
    val num: Int get() = if (!isValid) 0 else if (choice == CompositionAspectChoice.Custom) customWidth else choice.width
    val den: Int get() = if (!isValid) 0 else if (choice == CompositionAspectChoice.Custom) customHeight else choice.height

    val label: String get() = if (choice == CompositionAspectChoice.Custom && isValid)
        "$customWidth:$customHeight" else choice.label

    /** Compact button label; native derives from the actual kept-area dimensions. */
    fun captureLabel(rawWidth: Int, rawHeight: Int): String {
        if (!isNative) return when (choice) {
            CompositionAspectChoice.XPan -> "65:24"
            else -> label
        }
        if (rawWidth <= 0 || rawHeight <= 0) return "Full"
        val width = maxOf(rawWidth, rawHeight)
        val height = minOf(rawWidth, rawHeight)
        // Small sensor padding differences should not turn 4:3 into an unreadable fraction.
        val common = listOf(4 to 3, 3 to 2, 5 to 4, 1 to 1, 16 to 9)
        val ratio = width.toDouble() / height
        val nearest = common.minBy { kotlin.math.abs(ratio - it.first.toDouble() / it.second) }
        if (kotlin.math.abs(ratio - nearest.first.toDouble() / nearest.second) / ratio < .005)
            return "${nearest.first}:${nearest.second}"
        var a = width
        var b = height
        while (b != 0) { val r = a % b; a = b; b = r }
        val reduced = "${width / a}:${height / a}"
        return if (reduced.length <= 7) reduced else "Full"
    }

    fun sanitized(): CompositionAspect = if (isValid) this else CompositionAspect()
}

/** Resolved global aspect and per-lens multiplier, independent of capture posture. */
data class CompositionFraming(val factor100: Int = 100, val aspect: CompositionAspect = CompositionAspect()) {
    val factor: Double get() = factor100 / 100.0
    val isActive: Boolean get() = factor100 != 100 || !aspect.isNative
}

/** Up to three ordered photo aspect presets plus the fixed native frame (index 0). */
data class GlobalCompositionAspects(
    val presets: List<CompositionAspect> = defaultPresets(),
    val selectedIndex: Int = 0
) {
    fun sanitized(): GlobalCompositionAspects {
        val valid = presets.take(MAX_PRESETS).withIndex().filter { it.value.isValid && !it.value.isNative }
        return copy(presets = valid.map { it.value },
            selectedIndex = valid.indexOfFirst {
                it.index + 1 == selectedIndex && it.value.enabled
            } + 1)
    }

    val active: CompositionAspect get() = sanitized().let { it.presets.getOrNull(it.selectedIndex - 1) ?: CompositionAspect() }

    fun cycle(): GlobalCompositionAspects = sanitized().let {
        val next = it.presets.indices.firstOrNull { index ->
            index + 1 > it.selectedIndex && it.presets[index].enabled
        }
        it.copy(selectedIndex = if (next == null) 0 else next + 1)
    }

    /** Edit an existing row or append at the end, never exceeding three. */
    fun withPreset(index: Int, aspect: CompositionAspect): GlobalCompositionAspects {
        val clean = sanitized()
        if (!aspect.isValid || aspect.isNative || index !in 0 until MAX_PRESETS || index > clean.presets.size) return clean
        val next = clean.presets.toMutableList().apply {
            if (index == size) add(aspect) else this[index] = aspect
        }
        return clean.copy(presets = next).sanitized()
    }

    fun withoutPreset(index: Int): GlobalCompositionAspects {
        val clean = sanitized()
        if (index !in clean.presets.indices) return clean
        val selected = when {
            clean.selectedIndex == index + 1 -> 0
            clean.selectedIndex > index + 1 -> clean.selectedIndex - 1
            else -> clean.selectedIndex
        }
        return clean.copy(presets = clean.presets.filterIndexed { i, _ -> i != index }, selectedIndex = selected)
    }

    fun movePreset(from: Int, to: Int): GlobalCompositionAspects {
        val clean = sanitized()
        if (from !in clean.presets.indices || to !in clean.presets.indices || from == to) return clean
        // Move by index, not equality: identical ratios are allowed.
        val order = clean.presets.indices.toMutableList().apply { add(to, removeAt(from)) }
        return clean.copy(presets = order.map { clean.presets[it] },
            selectedIndex = order.indexOf(clean.selectedIndex - 1) + 1)
    }

    companion object {
        const val MAX_PRESETS = 3
        fun defaultPresets(): List<CompositionAspect> = listOf(
            CompositionAspect(CompositionAspectChoice.ThreeTwo),
            CompositionAspect(CompositionAspectChoice.Square),
            CompositionAspect(CompositionAspectChoice.SixteenNine)
        )
    }
}

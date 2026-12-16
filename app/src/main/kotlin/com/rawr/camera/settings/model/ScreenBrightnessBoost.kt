package com.rawr.camera.settings.model

/** Display-only override. Enabled is session state unless rememberOnRelaunch is opted in. */
data class ScreenBrightnessBoost(
    val enabled: Boolean = false,
    val percent: Int = DEFAULT_PERCENT,
    val rememberOnRelaunch: Boolean = false
) {
    fun sanitized(): ScreenBrightnessBoost = copy(percent = normalizePercent(percent))

    fun forRelaunch(): ScreenBrightnessBoost = sanitized().copy(enabled = enabled && rememberOnRelaunch)

    /** Null means use the normal Android brightness policy. */
    val overrideFraction: Float? get() = if (enabled) normalizePercent(percent) / 100f else null

    companion object {
        const val MIN_PERCENT = 75
        const val MAX_PERCENT = 100
        const val DEFAULT_PERCENT = 85
        const val STEP_PERCENT = 5

        fun normalizePercent(value: Int): Int =
            ((value.coerceIn(MIN_PERCENT, MAX_PERCENT) - MIN_PERCENT + STEP_PERCENT / 2) /
                STEP_PERCENT) * STEP_PERCENT + MIN_PERCENT
    }
}

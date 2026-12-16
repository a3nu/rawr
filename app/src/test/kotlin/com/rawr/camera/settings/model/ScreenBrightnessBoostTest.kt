package com.rawr.camera.settings.model

import com.rawr.camera.model.CaptureElement
import com.rawr.camera.model.CaptureMode
import com.rawr.camera.model.ControlSlot
import com.rawr.camera.model.toViewfinderQuickState
import com.rawr.camera.settings.architecture.PersistentSettingsController
import com.rawr.camera.settings.architecture.SetFnShortcut
import com.rawr.camera.settings.architecture.SetRememberScreenBrightnessBoost
import com.rawr.camera.settings.architecture.SetScreenBrightnessBoostEnabled
import com.rawr.camera.settings.architecture.SetScreenBrightnessBoostPercent
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

class ScreenBrightnessBoostTest {
    @Test fun defaultsDoNotOverrideSystemBrightness() {
        val boost = ScreenBrightnessBoost()
        assertFalse(boost.enabled)
        assertFalse(boost.rememberOnRelaunch)
        assertEquals(85, boost.percent)
        assertNull(boost.overrideFraction)
    }

    @Test fun selectedBrightnessIsBoundedAndSnapped() {
        assertEquals(75, ScreenBrightnessBoost.normalizePercent(Int.MIN_VALUE))
        assertEquals(80, ScreenBrightnessBoost.normalizePercent(78))
        assertEquals(85, ScreenBrightnessBoost.normalizePercent(87))
        assertEquals(90, ScreenBrightnessBoost.normalizePercent(88))
        assertEquals(100, ScreenBrightnessBoost.normalizePercent(Int.MAX_VALUE))
        assertEquals(.85f, ScreenBrightnessBoost(enabled = true).overrideFraction)
    }

    @Test fun rememberingRestoresLastStateNotAnUnconditionalOn() {
        for (enabled in listOf(false, true)) for (remember in listOf(false, true)) {
            val boost = ScreenBrightnessBoost(enabled, 90, remember)
            val restored = boost.forRelaunch()
            assertEquals(enabled && remember, restored.enabled)
            assertEquals(90, restored.percent)
            assertEquals(remember, restored.rememberOnRelaunch)
        }
    }

    @Test fun displaySettingsAndFnUseTheSameProjectedState() {
        val controller = PersistentSettingsController()
        controller.dispatch(SetScreenBrightnessBoostPercent(92))
        controller.dispatch(SetScreenBrightnessBoostEnabled(true))
        controller.dispatch(SetRememberScreenBrightnessBoost(true))
        val values = controller.state.value.values
        assertEquals(ScreenBrightnessBoost(true, 90, true), values.screenBrightnessBoost)
        assertEquals(values.screenBrightnessBoost, values.toViewfinderQuickState().screenBrightnessBoost)
        controller.dispatch(SetRememberScreenBrightnessBoost(false))
        assertTrue(controller.state.value.values.screenBrightnessBoost.enabled)
        assertFalse(controller.state.value.values.screenBrightnessBoost.forRelaunch().enabled)
        controller.dispatch(SetFnShortcut(ControlSlot.ShutterRightTop, CaptureElement.ScreenBrightnessBoost))
        assertEquals(CaptureElement.ScreenBrightnessBoost,
            controller.state.value.values.controlArrangement.element(CaptureMode.Photo, ControlSlot.ShutterRightTop))
    }
}

package com.rawr.camera.settings.preferences

import android.content.Context
import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.intPreferencesKey
import androidx.datastore.preferences.core.mutablePreferencesOf
import androidx.test.core.app.ApplicationProvider
import com.rawr.camera.settings.model.ScreenBrightnessBoost
import com.rawr.camera.settings.model.SettingsCatalog
import kotlin.test.Test
import kotlin.test.assertEquals
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class ScreenBrightnessBoostPreferencesTest {
    private val defaults = SettingsCatalog.initialState().values
    private val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)

    @Test fun stateAndPercentageRoundTripWithOptInOnly() {
        for (enabled in listOf(false, true)) for (remember in listOf(false, true)) {
            val boost = ScreenBrightnessBoost(enabled, 95, remember)
            val encoded = repository.encodeForBackup(defaults.copy(screenBrightnessBoost = boost))
            assertEquals(boost.forRelaunch(), repository.decodeBackup(encoded)!!.screenBrightnessBoost)
        }
    }

    @Test fun olderPreferencesAndInvalidValuesAreSafe() {
        assertEquals(ScreenBrightnessBoost(), repository.decodeBackup(mutablePreferencesOf())!!.screenBrightnessBoost)
        val old = mutablePreferencesOf(
            booleanPreferencesKey("frame_screen_brightness_boost_enabled") to true,
            booleanPreferencesKey("frame_screen_brightness_boost_remember") to false,
            intPreferencesKey("frame_screen_brightness_boost_percent") to 900
        )
        assertEquals(ScreenBrightnessBoost(false, 100, false), repository.decodeBackup(old)!!.screenBrightnessBoost)
    }
}

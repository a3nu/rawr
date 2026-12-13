package com.rawr.camera.settings.preferences

import android.content.Context
import androidx.test.core.app.ApplicationProvider
import androidx.datastore.preferences.core.intPreferencesKey
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.datastore.preferences.core.mutablePreferencesOf
import com.rawr.camera.settings.model.*
import kotlin.test.Test
import kotlin.test.assertEquals
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class CompositionAppearancePreferencesTest {
    @Test fun globalAppearanceRoundTripsThroughBackup() {
        val defaults = SettingsCatalog.initialState().values
        val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)
        for (style in FramelineStyle.entries) {
            for (colour in FramelineColour.entries) {
                val appearance = CompositionAppearance(style, colour, FramelineThickness.Thick, 40)
                val values = defaults.copy(compositionAppearance = appearance, compositionGridInside = true)
                val restored = repository.decodeBackup(repository.encodeForBackup(values))!!
                assertEquals(appearance, restored.compositionAppearance)
                assertEquals(true, restored.compositionGridInside)
            }
        }
    }

    @Test fun legacyHiddenFramelinesCannotRestoreInvisibleCrop() {
        val defaults = SettingsCatalog.initialState().values
        val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)
        for (style in FramelineStyle.entries) {
            for (dim in listOf(0, 5, 10, 15, 25, 100)) {
                // Construct old persisted keys directly, bypassing the new encoder's sanitization.
                val old = mutablePreferencesOf(
                    stringPreferencesKey("composition_frameline_style") to style.name,
                    intPreferencesKey("composition_outside_dimming") to dim
                )
                val expected = if (style == FramelineStyle.None) dim.coerceAtLeast(15) else dim
                val restored = repository.decodeBackup(old)!!.compositionAppearance
                assertEquals(style, restored.style)
                assertEquals(expected, restored.dimPercent)
                val values = defaults.copy(compositionAppearance = restored.copy(dimPercent = dim))
                assertEquals(restored, repository.decodeBackup(repository.encodeForBackup(values))!!.compositionAppearance)
            }
        }
    }

    @Test fun jpegCropPreferenceRoundTripsThroughBackup() {
        val defaults = SettingsCatalog.initialState().values
        val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)
        for (enabled in listOf(false, true)) {
            val values = defaults.copy(jpegCompositionCrop = enabled)
            val restored = repository.decodeBackup(repository.encodeForBackup(values))!!
            assertEquals(enabled, restored.jpegCompositionCrop)
        }
    }

    @Test fun newSmallCropSelectionsRoundTripThroughBackup() {
        val defaults = SettingsCatalog.initialState().values
        val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)
        for (factor in 105..109) {
            val selections = mapOf("35" to CompositionPreset(factor, "crop"))
            val values = defaults.copy(rememberCompositionSelections = true, lastCompositionSelections = selections)
            val restored = repository.decodeBackup(repository.encodeForBackup(values))!!
            assertEquals(selections, restored.lastCompositionSelections)
        }
    }

    @Test fun remembersOnlyWhenEnabled() {
        val defaults = SettingsCatalog.initialState().values
        val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)
        val selections = mapOf("14" to CompositionPreset(143, "20"), "35" to CompositionPreset(127, "44.5"))
        val values = defaults.copy(rememberCompositionSelections = true, lastCompositionSelections = selections)
        val restored = repository.decodeBackup(repository.encodeForBackup(values))!!
        assertEquals(true, restored.rememberCompositionSelections)
        assertEquals(selections, restored.lastCompositionSelections)
        val off = repository.decodeBackup(repository.encodeForBackup(values.copy(rememberCompositionSelections = false)))!!
        assertEquals(false, off.rememberCompositionSelections)
        assertEquals(emptyMap(), off.lastCompositionSelections)
    }
}

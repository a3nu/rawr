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
    @Test fun globalAspectSlotsRoundTripIndependentlyOfLensMemory() {
        val defaults = SettingsCatalog.initialState().values
        val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)
        val aspects = GlobalCompositionAspects().withPreset(1,
            CompositionAspect(CompositionAspectChoice.Custom, 7, 3)).copy(selectedIndex = 2)
        val values = defaults.copy(globalCompositionAspects = aspects, rememberCompositionSelections = false)
        val restored = repository.decodeBackup(repository.encodeForBackup(values))!!
        assertEquals(aspects, restored.globalCompositionAspects)
        assertEquals(false, restored.rememberCompositionSelections)
        assertEquals(defaults.lensProfiles, restored.lensProfiles)
    }

    @Test fun disabledAspectPresetsRoundTrip() {
        val defaults = SettingsCatalog.initialState().values
        val repository = SettingsPreferencesRepository(
            ApplicationProvider.getApplicationContext<Context>(), defaults)
        val original = GlobalCompositionAspects()
        val aspects = original.withPreset(1, original.presets[1].copy(enabled = false))
        val restored = repository.decodeBackup(
            repository.encodeForBackup(defaults.copy(globalCompositionAspects = aspects)))!!
        assertEquals(aspects, restored.globalCompositionAspects)
    }

    @Test fun orderedAndEmptyAspectListsRoundTrip() {
        val defaults = SettingsCatalog.initialState().values
        val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)
        for (count in 0..3) {
            val aspects = GlobalCompositionAspects(GlobalCompositionAspects.defaultPresets().reversed().take(count), count)
            val restored = repository.decodeBackup(repository.encodeForBackup(defaults.copy(globalCompositionAspects = aspects)))!!
            assertEquals(aspects, restored.globalCompositionAspects)
        }
        val key = stringPreferencesKey("frame_global_aspects")
        val empty = mutablePreferencesOf(key to """{"presetCount":0,"selectedIndex":3}""")
        assertEquals(GlobalCompositionAspects(emptyList()), repository.decodeBackup(empty)!!.globalCompositionAspects)
    }

    @Test fun legacyAndMalformedGlobalAspectsUseSafeDefaults() {
        val defaults = SettingsCatalog.initialState().values
        val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)
        val key = stringPreferencesKey("frame_global_aspects")
        val old = mutablePreferencesOf(stringPreferencesKey("photo_aspect_id") to "3:2")
        assertEquals(defaults.globalCompositionAspects, repository.decodeBackup(old)!!.globalCompositionAspects)
        val malformed = mutablePreferencesOf(key to """{"selectedIndex":99,"slot1":{"choice":"custom","width":0,"height":3},"slot2":{"choice":"5:4","width":4,"height":3}}""")
        val restored = repository.decodeBackup(malformed)!!.globalCompositionAspects
        assertEquals(0, restored.selectedIndex)
        assertEquals(defaults.globalCompositionAspects.presets[0], restored.presets[0])
        assertEquals(CompositionAspectChoice.FiveFour, restored.presets[1].choice)
        assertEquals(defaults.globalCompositionAspects.presets[2], restored.presets[2])
    }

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

package com.rawr.camera.settings.preferences

import android.content.Context
import androidx.test.core.app.ApplicationProvider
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

    @Test fun jpegCropPreferenceRoundTripsThroughBackup() {
        val defaults = SettingsCatalog.initialState().values
        val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)
        for (enabled in listOf(false, true)) {
            val values = defaults.copy(jpegCompositionCrop = enabled)
            val restored = repository.decodeBackup(repository.encodeForBackup(values))!!
            assertEquals(enabled, restored.jpegCompositionCrop)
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

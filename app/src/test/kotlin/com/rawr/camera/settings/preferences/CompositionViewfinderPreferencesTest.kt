package com.rawr.camera.settings.preferences

import android.content.Context
import androidx.datastore.preferences.core.mutablePreferencesOf
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.test.core.app.ApplicationProvider
import com.rawr.camera.settings.model.CompositionViewfinderMode
import com.rawr.camera.settings.model.SettingsCatalog
import kotlin.test.Test
import kotlin.test.assertEquals
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class CompositionViewfinderPreferencesTest {
    private val defaults = SettingsCatalog.initialState().values
    private val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)

    @Test fun bothModesRoundTripAndInvalidValuesDefaultToOvf() {
        for (mode in CompositionViewfinderMode.entries) {
            val encoded = repository.encodeForBackup(defaults.copy(compositionViewfinderMode = mode))
            assertEquals(mode, repository.decodeBackup(encoded)!!.compositionViewfinderMode)
        }
        assertEquals(CompositionViewfinderMode.OVF, repository.decodeBackup(mutablePreferencesOf())!!.compositionViewfinderMode)
        val invalid = mutablePreferencesOf(stringPreferencesKey("frame_composition_viewfinder_mode") to "invalid")
        assertEquals(CompositionViewfinderMode.OVF, repository.decodeBackup(invalid)!!.compositionViewfinderMode)
    }
}

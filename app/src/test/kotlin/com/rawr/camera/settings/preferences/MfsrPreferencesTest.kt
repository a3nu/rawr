package com.rawr.camera.settings.preferences

import android.content.Context
import androidx.datastore.preferences.core.mutablePreferencesOf
import androidx.test.core.app.ApplicationProvider
import com.rawr.camera.settings.model.MfsrScale
import com.rawr.camera.settings.model.MfsrSettings
import com.rawr.camera.settings.model.SettingsCatalog
import kotlin.test.Test
import kotlin.test.assertEquals
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class MfsrPreferencesTest {
    private val defaults = SettingsCatalog.initialState().values
    private val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)

    @Test fun settingsRoundTripAndStartAtTheDefaults() {
        assertEquals(MfsrSettings(MfsrScale.X15, autoFrames = true, frames = 12, strict = false, guide = false),
            repository.decodeBackup(mutablePreferencesOf())!!.mfsr)
        for (mfsr in listOf(MfsrSettings(MfsrScale.X2, false, 20, strict = true, guide = false),
            MfsrSettings(MfsrScale.X1, true, 6, strict = false, guide = true))) {
            val encoded = repository.encodeForBackup(defaults.copy(mfsr = mfsr))
            assertEquals(mfsr, repository.decodeBackup(encoded)!!.mfsr)
        }
    }
}

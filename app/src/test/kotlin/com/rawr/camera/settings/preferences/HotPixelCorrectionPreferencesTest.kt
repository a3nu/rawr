package com.rawr.camera.settings.preferences

import android.content.Context
import androidx.datastore.preferences.core.mutablePreferencesOf
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.test.core.app.ApplicationProvider
import com.rawr.camera.settings.model.HotPixelCorrection
import com.rawr.camera.settings.model.SettingsCatalog
import kotlin.test.Test
import kotlin.test.assertEquals
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class HotPixelCorrectionPreferencesTest {
    private val defaults = SettingsCatalog.initialState().values
    private val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)
    private val key = stringPreferencesKey("photo_single_jpeg_hot_pixel_correction")

    @Test fun legacyEnabledLevelsMigrateToHighAndOffStaysOff() {
        for (level in HotPixelCorrection.entries) {
            val old = mutablePreferencesOf(key to level.name)
            assertEquals(level.asToggle(), repository.decodeBackup(old)!!.singleJpegHotPixelCorrection)
            val encoded = repository.encodeForBackup(defaults.copy(singleJpegHotPixelCorrection = level))
            assertEquals(level.asToggle().name, encoded[key])
        }
        assertEquals(HotPixelCorrection.Off, repository.decodeBackup(mutablePreferencesOf())!!.singleJpegHotPixelCorrection)
        assertEquals(HotPixelCorrection.Off, repository.decodeBackup(mutablePreferencesOf(key to "invalid"))!!.singleJpegHotPixelCorrection)
    }
}

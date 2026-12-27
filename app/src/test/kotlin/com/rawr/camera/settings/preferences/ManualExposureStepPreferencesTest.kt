package com.rawr.camera.settings.preferences

import android.content.Context
import androidx.datastore.preferences.core.mutablePreferencesOf
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.test.core.app.ApplicationProvider
import com.rawr.camera.model.ManualExposureStep
import com.rawr.camera.settings.model.SettingsCatalog
import kotlin.test.Test
import kotlin.test.assertEquals
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class ManualExposureStepPreferencesTest {
    private val defaults = SettingsCatalog.initialState().values
    private val repository = SettingsPreferencesRepository(ApplicationProvider.getApplicationContext<Context>(), defaults)

    @Test fun everyOptionRoundTripsAndBelongsToInterface() {
        for (step in ManualExposureStep.entries) {
            val encoded = repository.encodeForBackup(defaults.copy(manualExposureStep = step))
            assertEquals(step, repository.decodeBackup(encoded)!!.manualExposureStep)
        }
        assertEquals(BackupSection.Interface, BackupSection.sectionOf("frame_manual_exposure_step"))
    }

    @Test fun legacyAndInvalidValuesDefaultToOriginalBehaviour() {
        val old = mutablePreferencesOf(stringPreferencesKey("exposure_step") to "Half")
        assertEquals(ManualExposureStep.Default, repository.decodeBackup(old)!!.manualExposureStep)
        val invalid = mutablePreferencesOf(stringPreferencesKey("frame_manual_exposure_step") to "unknown")
        assertEquals(ManualExposureStep.Default, repository.decodeBackup(invalid)!!.manualExposureStep)
    }
}

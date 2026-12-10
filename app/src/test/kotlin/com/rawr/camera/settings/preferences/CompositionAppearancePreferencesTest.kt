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
        val appearance = CompositionAppearance(FramelineStyle.Dashed, FramelineColour.Yellow,
            FramelineThickness.Thick, 40)
        val values = defaults.copy(compositionAppearance = appearance, compositionGridInside = true)
        val restored = repository.decodeBackup(repository.encodeForBackup(values))!!
        assertEquals(appearance, restored.compositionAppearance)
        assertEquals(true, restored.compositionGridInside)
    }
}

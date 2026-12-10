package com.rawr.camera.model

import com.rawr.camera.architecture.CaptureReducer
import com.rawr.camera.architecture.CycleCompositionPreset
import com.rawr.camera.fixtures.CaptureFixtures
import com.rawr.camera.settings.model.CompositionCrop
import com.rawr.camera.settings.model.CompositionPreset
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class CompositionCaptureTest {
    private val initial = CaptureUiState(CaptureFixtures.baseline())
    private val config = CompositionCrop(enabled = true, presets = listOf(
        CompositionPreset(117, "28"), CompositionPreset(146, "35"), CompositionPreset(175, "42")))

    @Test fun cyclesInConfiguredOrderWithoutChangingLensOrOtherState() {
        var state = initial
        for (preset in config.presets) {
            state = CaptureReducer.reduce(state, CycleCompositionPreset(initial.selectedLensId, config))
            assertEquals(preset, state.compositionPreset(initial.selectedLensId, config))
            assertEquals(initial, state.copy(compositionSelections = emptyMap()))
        }
        assertEquals(initial, CaptureReducer.reduce(state, CycleCompositionPreset(initial.selectedLensId, config)))
    }

    @Test fun rememberedSelectionIsSessionLocalAndDisabledInVideoOrJpegOnly() {
        val state = initial.cycleComposition(initial.selectedLensId, config)
        val lens = initial.selectedLensId
        val video = state.copy(captureMode = CaptureMode.Video)
        assertNull(video.compositionPreset(lens, config))
        assertEquals(video, video.cycleComposition(lens, config))
        val jpeg = state.copy(dngEnabled = false, jpegEnabled = true, capabilities = state.capabilities.copy(dngOnly = false))
        assertNull(jpeg.compositionPreset(lens, config))
        assertEquals(jpeg, jpeg.cycleComposition(lens, config))
        assertNull(state.compositionPreset(lens, config.copy(enabled = false)))
        assertNull(state.compositionPreset(lens, config.copy(presets = config.presets.drop(1))))
        assertEquals(config.presets.first(), video.copy(captureMode = CaptureMode.Photo).compositionPreset(lens, config))
        assertEquals(state, state.cycleComposition("not-selected", config))
        val anotherLens = state.copy(selectedLensId = "other")
        assertNull(anotherLens.compositionPreset("other", config))
        assertEquals(config.presets.first(), anotherLens.copy(selectedLensId = lens).compositionPreset(lens, config))
    }

    @Test fun centeredBoundsUseTheImageNotTheLetterboxedSurface() {
        val bounds = compositionBounds(300f, 400f, 4000, 3000, 1.5)
        assertEquals(50f, bounds.left, .001f)
        assertEquals(66.66667f, bounds.top, .001f)
        assertEquals(200f, bounds.width, .001f)
        val letterbox = compositionBounds(300f, 400f, 4000, 2000, 2.0)
        assertEquals(100f, letterbox.left, .001f)
        assertEquals(100f, letterbox.top, .001f)
        assertEquals(100f, letterbox.width, .001f)
        assertEquals(200f, letterbox.height, .001f)
    }
}

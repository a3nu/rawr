package com.rawr.camera.model

import com.rawr.camera.architecture.CaptureReducer
import com.rawr.camera.architecture.CycleCompositionPreset
import com.rawr.camera.architecture.RestoreCompositionSelections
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

    @Test fun rememberedSelectionIsSessionLocalAndDisabledWhenNoOutputFollowsCrop() {
        val state = initial.cycleComposition(initial.selectedLensId, config)
        val lens = initial.selectedLensId
        val video = state.copy(captureMode = CaptureMode.Video)
        assertNull(video.compositionPreset(lens, config))
        assertEquals(video, video.cycleComposition(lens, config))
        val jpeg = state.copy(dngEnabled = false, jpegEnabled = true, capabilities = state.capabilities.copy(dngOnly = false))
        assertEquals(config.presets.first(), jpeg.compositionPreset(lens, config))
        val uncroppedJpeg = jpeg.copy(jpegCompositionCrop = false)
        assertNull(uncroppedJpeg.compositionPreset(lens, config))
        assertEquals(uncroppedJpeg, uncroppedJpeg.cycleComposition(lens, config))
        assertEquals(config.presets.first(), uncroppedJpeg.copy(dngEnabled = true).compositionPreset(lens, config))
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
    @Test fun restoredSelectionsDoNotChangeOtherCaptureState() {
        val saved = mapOf(initial.selectedLensId to config.presets[1], "other" to config.presets[2])
        val state = CaptureReducer.reduce(initial, RestoreCompositionSelections(saved))
        assertEquals(config.presets[1], state.compositionPreset(initial.selectedLensId, config))
        assertEquals(initial, state.copy(compositionSelections = emptyMap()))
        val next = state.cycleComposition(initial.selectedLensId, config)
        assertEquals(config.presets[2], next.compositionPreset(initial.selectedLensId, config))
        assertEquals(mapOf("other" to config.presets[2]), next.cycleComposition(initial.selectedLensId, config).compositionSelections)
    }

    @Test fun allCropFactorsAgreeWithNormalizedMetadataBounds() {
        for (factor100 in 110..200) {
            val factor = factor100 / 100.0
            val margin = (factor100 - 100) / (2.0 * factor100)
            for ((width, height) in listOf(1080f to 1440f, 1080f to 1800f, 1440f to 1080f)) {
                val full = compositionBounds(width, height, 4000, 3000, 1.0)
                val crop = compositionBounds(width, height, 4000, 3000, factor)
                assertEquals(margin, ((crop.left - full.left) / full.width).toDouble(), 1e-6)
                assertEquals(margin, ((crop.top - full.top) / full.height).toDouble(), 1e-6)
                assertEquals(1.0 - margin, ((crop.right - full.left) / full.width).toDouble(), 1e-6)
                assertEquals(1.0 - margin, ((crop.bottom - full.top) / full.height).toDouble(), 1e-6)
            }
        }
    }
}

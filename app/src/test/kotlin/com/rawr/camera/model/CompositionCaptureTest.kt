package com.rawr.camera.model

import com.rawr.camera.architecture.CaptureReducer
import com.rawr.camera.architecture.CycleCompositionPreset
import com.rawr.camera.architecture.RestoreCompositionSelections
import com.rawr.camera.fixtures.CaptureFixtures
import com.rawr.camera.settings.model.CompositionCrop
import com.rawr.camera.settings.model.CompositionPreset
import com.rawr.camera.integration.compositionPreviewRequest
import com.rawr.camera.integration.CompositionPreviewRequest
import com.rawr.camera.settings.model.CompositionViewfinderMode
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class CompositionCaptureTest {
    private val initial = CaptureUiState(CaptureFixtures.baseline())
    private val config = CompositionCrop(enabled = true, presets = listOf(
        CompositionPreset(117, "28"), CompositionPreset(146, "35"), CompositionPreset(175, "42")))

    @Test fun evfRequestSupportsAllFourCompositionCasesAndOutputGates() {
        val native = initial.copy(dngEnabled = true)
        val cropped = native.cycleComposition(native.selectedLensId, config)
        val aspect = native.copy(globalCompositionAspects = native.globalCompositionAspects.copy(selectedIndex = 3))
        val combined = cropped.copy(globalCompositionAspects = aspect.globalCompositionAspects)
        val evf = CompositionViewfinderMode.EVF
        val ovf = CompositionViewfinderMode.OVF
        assertEquals(CompositionPreviewRequest(), compositionPreviewRequest(evf, native, config))
        assertEquals(CompositionPreviewRequest(true, 16, 9, 100), compositionPreviewRequest(evf, aspect, null))
        assertEquals(CompositionPreviewRequest(true, 0, 0, 117), compositionPreviewRequest(evf, cropped, config))
        assertEquals(CompositionPreviewRequest(true, 16, 9, 117), compositionPreviewRequest(evf, combined, config))
        for (state in listOf(native, cropped, aspect, combined)) {
            assertEquals(CompositionPreviewRequest(), compositionPreviewRequest(ovf, state, config))
            assertEquals(CompositionPreviewRequest(), compositionPreviewRequest(evf, state.copy(captureMode = CaptureMode.Video), config))
        }
        val jpeg = combined.copy(dngEnabled = false, jpegEnabled = true, jpegCompositionCrop = false,
            capabilities = combined.capabilities.copy(dngOnly = false))
        assertEquals(CompositionPreviewRequest(), compositionPreviewRequest(evf, jpeg, config))
        assertEquals(CompositionPreviewRequest(true, 16, 9, 117), compositionPreviewRequest(evf, jpeg.copy(jpegCompositionCrop = true), config))
        assertEquals(evf, ovf.toggled())
        assertEquals(ovf, evf.toggled())
    }

    @Test fun globalAspectCycleDoesNotChangeLensOrCompositionSelection() {
        val cropped = initial.cycleComposition(initial.selectedLensId, config)
        var state = cropped
        for (index in listOf(1, 2, 3, 0)) {
            state = CaptureReducer.reduce(state, com.rawr.camera.architecture.CycleCompositionAspect)
            assertEquals(index, state.globalCompositionAspects.selectedIndex)
            assertEquals(cropped, state.copy(globalCompositionAspects = cropped.globalCompositionAspects))
        }
        val video = state.copy(captureMode = CaptureMode.Video)
        assertEquals(video, CaptureReducer.reduce(video, com.rawr.camera.architecture.CycleCompositionAspect))
    }

    @Test fun unavailableAspectCyclingPreservesRememberedSelection() {
        val selected = initial.copy(
            globalCompositionAspects =
                initial.globalCompositionAspects.copy(selectedIndex = 2)
        )
        val jpeg = selected.copy(
            dngEnabled = false,
            jpegEnabled = true,
            jpegCompositionCrop = false,
            capabilities = selected.capabilities.copy(dngOnly = false)
        )
        val action = com.rawr.camera.architecture.CycleCompositionAspect

        assertEquals(false, jpeg.compositionAvailable())
        assertEquals(jpeg, CaptureReducer.reduce(jpeg, action))
        assertEquals(true, jpeg.compositionFraming(jpeg.selectedLensId, null).aspect.isNative)

        val restored = jpeg.copy(dngEnabled = true)
        assertEquals(true, restored.compositionAvailable())
        assertEquals(
            selected.globalCompositionAspects.active,
            restored.compositionFraming(restored.selectedLensId, null).aspect
        )
        assertEquals(3, CaptureReducer.reduce(restored, action).globalCompositionAspects.selectedIndex)

        val croppedJpeg = jpeg.copy(jpegCompositionCrop = true)
        assertEquals(3, CaptureReducer.reduce(croppedJpeg, action).globalCompositionAspects.selectedIndex)

        val dngOnly = jpeg.copy(capabilities = jpeg.capabilities.copy(dngOnly = true))
        assertEquals(3, CaptureReducer.reduce(dngOnly, action).globalCompositionAspects.selectedIndex)
    }

    @Test fun disabledCompositionPresetsAreSkipped() {
        val lens = initial.selectedLensId
        val filtered = config.copy(presets = config.presets.mapIndexed { i, p ->
            p.copy(enabled = i != 1)
        })
        val first = initial.cycleComposition(lens, filtered)
        assertEquals(config.presets[0], first.compositionPreset(lens, filtered))
        val second = first.cycleComposition(lens, filtered)
        assertEquals(config.presets[2], second.compositionPreset(lens, filtered))
        assertEquals(initial, second.cycleComposition(lens, filtered))

        val disabled = config.copy(presets = config.presets.map { it.copy(enabled = false) })
        assertEquals(initial, initial.cycleComposition(lens, disabled))
        assertNull(first.compositionPreset(lens, disabled))
    }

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

    @Test fun aspectOnlyWorksWithoutLensPresetsAndRespectsOutputGates() {
        val state = initial.copy(globalCompositionAspects = initial.globalCompositionAspects.copy(selectedIndex = 3))
        val lens = state.selectedLensId
        val framing = state.compositionFraming(lens, null)
        assertEquals(100, framing.factor100)
        assertEquals(16, framing.aspect.num)
        assertEquals(9, framing.aspect.den)
        val cropped = state.cycleComposition(lens, config).compositionFraming(lens, config)
        assertEquals(config.presets.first().factor100, cropped.factor100)
        assertEquals(framing.aspect, cropped.aspect)
        val jpeg = state.copy(dngEnabled = false, jpegEnabled = true,
            capabilities = state.capabilities.copy(dngOnly = false), jpegCompositionCrop = false)
        assertEquals(false, jpeg.compositionFraming(lens, config).isActive)
        assertEquals(false, state.copy(captureMode = CaptureMode.Video).compositionFraming(lens, config).isActive)
    }

    @Test fun aspectBoundsAndFocalCropUseTheSameSensorRectangle() {
        val wide = com.rawr.camera.settings.model.CompositionAspect(com.rawr.camera.settings.model.CompositionAspectChoice.SixteenNine)
        val full = compositionBounds(300f, 400f, 4000, 3000, 1.0)
        val aspect = compositionBounds(300f, 400f, 4000, 3000,
            com.rawr.camera.settings.model.CompositionFraming(100, wide))
        assertEquals(225f, aspect.width, .001f)
        assertEquals(400f, aspect.height, .001f)
        val crop = compositionBounds(300f, 400f, 4000, 3000,
            com.rawr.camera.settings.model.CompositionFraming(150, wide))
        assertEquals(150f, crop.width, .001f)
        assertEquals(400f / 1.5f, crop.height, .001f)
        assertEquals(full.left + full.width / 2, crop.left + crop.width / 2, .001f)
        assertEquals(full.top + full.height / 2, crop.top + crop.height / 2, .001f)
        for (choice in com.rawr.camera.settings.model.CompositionAspectChoice.entries) {
            val a = com.rawr.camera.settings.model.CompositionAspect(choice, 65, 24)
            for (factor in listOf(100, 105, 143, 200)) {
                val f = com.rawr.camera.settings.model.CompositionFraming(factor, a)
                val bounds = compositionBounds(300f, 500f, 4000, 3000, f)
                val image = compositionBounds(300f, 500f, 4000, 3000, 1.0)
                val n = normalizedFramingRect(4000, 3000, a.num, a.den, factor)
                assertEquals(n.top, ((bounds.left - image.left) / image.width).toDouble(), 1e-6)
                assertEquals(n.left, ((bounds.top - image.top) / image.height).toDouble(), 1e-6)
                assertEquals(n.bottom, ((bounds.right - image.left) / image.width).toDouble(), 1e-6)
                assertEquals(n.right, ((bounds.bottom - image.top) / image.height).toDouble(), 1e-6)
            }
        }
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
        for (factor100 in 105..200) {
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

package com.rawr.camera.settings.model

import org.junit.Assert.*
import org.junit.Test

class CompositionAspectTest {
    @Test fun disabledAspectsAreSkippedAndDoNotResurrect() {
        val original = GlobalCompositionAspects(selectedIndex = 2)
        val disabled = original.withPreset(1, original.presets[1].copy(enabled = false))
        assertTrue(disabled.active.isNative)
        assertEquals(3, disabled.presets.size)
        assertFalse(disabled.presets[1].enabled)

        val first = disabled.cycle()
        assertEquals(1, first.selectedIndex)
        val second = first.cycle()
        assertEquals(3, second.selectedIndex)
        assertEquals(0, second.cycle().selectedIndex)

        val moved = second.movePreset(2, 0)
        assertEquals(second.active, moved.active)
        assertEquals(1, moved.selectedIndex)

        val restored = disabled.withPreset(1, original.presets[1])
        assertTrue(restored.active.isNative)

        val allDisabled = original.copy(
            presets = original.presets.map { it.copy(enabled = false) }
        ).sanitized()
        assertEquals(3, allDisabled.presets.size)
        assertEquals(allDisabled, allDisabled.cycle())
    }

    @Test fun defaultsAndCycle() {
        var settings = GlobalCompositionAspects()
        assertTrue(settings.active.isNative)
        for (choice in listOf(CompositionAspectChoice.ThreeTwo, CompositionAspectChoice.Square,
            CompositionAspectChoice.SixteenNine, CompositionAspectChoice.Native)) {
            settings = settings.cycle()
            assertEquals(choice, settings.active.choice)
        }
        assertEquals(GlobalCompositionAspects(), settings)
    }

    @Test fun globalAspectIsIndependentOfFocalLength() {
        val settings = GlobalCompositionAspects(selectedIndex = 3)
            .withPreset(2, CompositionAspect(CompositionAspectChoice.XPan))
        for (factor in listOf(100, 105, 143, 200)) {
            val framing = CompositionFraming(factor, settings.active)
            assertEquals(factor, framing.factor100)
            assertEquals(65, framing.aspect.num)
            assertEquals(24, framing.aspect.den)
            assertTrue(framing.isActive)
        }
        assertFalse(CompositionFraming().isActive)
        assertTrue(CompositionFraming(105).isActive)
    }

    @Test fun editingSlotDoesNotChangeSelectionOrOtherSlots() {
        val settings = GlobalCompositionAspects(selectedIndex = 2)
        val custom = CompositionAspect(CompositionAspectChoice.Custom, 7, 3)
        val edited = settings.withPreset(1, custom)
        assertEquals(2, edited.selectedIndex)
        assertEquals(custom, edited.active)
        assertEquals("7:3", edited.active.label)
        assertEquals(settings.presets[0], edited.presets[0])
        assertEquals(settings.presets[2], edited.presets[2])
        assertEquals(edited, edited.withPreset(-1, custom))
        assertEquals(edited, edited.withPreset(0, CompositionAspect()))
    }

    @Test fun customValidationAndSafeFallback() {
        val settings = GlobalCompositionAspects()
        for ((w, h) in listOf(0 to 3, 4 to 0, -1 to 2, 10001 to 1, 11 to 1, 1 to 11)) {
            val bad = CompositionAspect(CompositionAspectChoice.Custom, w, h)
            assertFalse(bad.isValid)
            assertEquals(0, bad.num)
            assertEquals(0, bad.den)
            assertEquals(settings, settings.withPreset(1, bad))
        }
        assertTrue(CompositionAspect(CompositionAspectChoice.Custom, 1, 10).isValid)
        assertTrue(CompositionAspect(CompositionAspectChoice.Custom, 10000, 1000).isValid)
        assertEquals(CompositionAspectChoice.Native, CompositionAspectChoice.fromId("unknown"))
    }

    @Test fun malformedStoredSettingsAreSafe() {
        val bad = GlobalCompositionAspects(listOf(CompositionAspect(),
            CompositionAspect(CompositionAspectChoice.Custom, 0, 1)), 99)
        assertEquals(GlobalCompositionAspects(emptyList()), bad.sanitized())
        assertTrue(bad.active.isNative)
        assertEquals(0, bad.cycle().selectedIndex)
    }

    @Test fun variableLengthCyclesAndEmptyList() {
        for (count in 0..3) {
            val start = GlobalCompositionAspects(GlobalCompositionAspects.defaultPresets().take(count))
            var current = start
            for (index in 1..count) {
                current = current.cycle()
                assertEquals(index, current.selectedIndex)
                assertEquals(start.presets[index - 1], current.active)
            }
            assertEquals(start, current.cycle())
        }
    }

    @Test fun addRemoveReorderPreservesActivePosition() {
        val start = GlobalCompositionAspects(selectedIndex = 2)
        val moved = start.movePreset(1, 0)
        assertEquals(start.active, moved.active)
        assertEquals(1, moved.selectedIndex)
        assertEquals(start.active, start.movePreset(0, 2).active)
        assertEquals(start.active, start.withoutPreset(0).active)
        assertTrue(start.withoutPreset(1).active.isNative)
        val empty = start.withoutPreset(0).withoutPreset(0).withoutPreset(0)
        assertEquals(GlobalCompositionAspects(emptyList()), empty)
        val added = empty.withPreset(0, start.presets[0])
        assertEquals(listOf(start.presets[0]), added.presets)
        assertEquals(added, added.withPreset(2, start.presets[1]))
        assertEquals(start, start.withPreset(3, start.presets[0]))
        val duplicates = GlobalCompositionAspects(List(3) { start.presets[0] }, 2)
        assertEquals(3, duplicates.movePreset(1, 2).selectedIndex)
    }

    @Test fun legacyLensPresetSchemaAndRangeUnchanged() {
        val preset = CompositionPreset(143, "50mm")
        assertTrue(CompositionCrop(true, listOf(preset)).problems().isEmpty())
        for (factor in listOf(100, 104, 201))
            assertTrue(CompositionCrop(true, listOf(preset.copy(factor100 = factor))).problems().isNotEmpty())
        for (factor in listOf(105, 200))
            assertTrue(CompositionCrop(true, listOf(preset.copy(factor100 = factor))).problems().isEmpty())
    }
}

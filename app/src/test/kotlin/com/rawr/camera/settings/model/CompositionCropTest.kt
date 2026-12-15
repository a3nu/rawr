package com.rawr.camera.settings.model

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull
import kotlin.test.assertTrue

class CompositionCropTest {
    @Test
    fun factorsAreExactHundredths() {
        for (n in 105..200) assertEquals(n, parseCompositionFactor(formatCompositionFactor(n)))
        for (invalid in listOf("1.04", "1.01", "2.01", "1.275", "NaN", "", "1", "-1.5", "1,27"))
            assertNull(parseCompositionFactor(invalid), invalid)
        assertEquals(150, parseCompositionFactor("1.5"))
        assertEquals(200, parseCompositionFactor("2"))
        assertEquals(1.0 / 6.0, CompositionPreset(150, "52.5").margin, 1e-12)
    }

    @Test
    fun duplicatePresetsAreRejected() {
        val preset = CompositionPreset(125, "44")
        assertTrue(CompositionCrop(true, listOf(preset, preset)).problems().isNotEmpty())
        assertTrue(CompositionCrop(true, listOf(
            preset, preset.copy(label = "Alternate")
        )).problems().isNotEmpty())
        assertTrue(CompositionCrop(true, listOf(
            preset, preset.copy(factor100 = 150)
        )).problems().isEmpty())
    }

    @Test
    fun presetValidation() {
        assertTrue(CompositionCrop().problems().isEmpty())
        val valid = CompositionCrop(true, listOf(CompositionPreset(127, "44.5")))
        assertTrue(valid.problems().isEmpty())
        for (factor in 105..200)
            assertTrue(valid.copy(presets = listOf(CompositionPreset(factor, "crop"))).problems().isEmpty())
        for (factor in listOf(0, 100, 104, 201))
            assertTrue(valid.copy(presets = listOf(CompositionPreset(factor, "crop"))).problems().isNotEmpty())
        assertTrue(valid.copy(presets = emptyList()).problems().isNotEmpty())
        assertTrue(valid.copy(presets = List(4) { CompositionPreset(127, "44.5") }).problems().isNotEmpty())
        assertTrue(valid.copy(presets = listOf(CompositionPreset(201, "70"))).problems().isNotEmpty())
        assertEquals(25, CompositionAppearance(dimPercent = 24).sanitized().dimPercent)
        assertEquals(40, CompositionAppearance(dimPercent = 40).sanitized().dimPercent)
    }
    @Test
    fun dimmingOptionsAndSanitizationAgreeForEveryStyle() {
        for (style in FramelineStyle.entries) {
            val minimum = if (style == FramelineStyle.None) 15 else 0
            val base = CompositionAppearance(style = style)
            assertEquals((minimum..100 step 5).toList(), base.dimmingOptions.toList())
            for (dim in -5..105) {
                val original = base.copy(dimPercent = dim)
                val expected = (if (dim in 0..100 && dim % 5 == 0) dim else 25).coerceAtLeast(minimum)
                val sanitized = original.sanitized()
                assertEquals(original.copy(dimPercent = expected), sanitized)
                assertTrue(sanitized.dimPercent in sanitized.dimmingOptions)
                assertEquals(sanitized, sanitized.sanitized())
            }
        }
    }

    @Test
    fun reconciledSelectionsCannotResurrectDeletedOrDisabledPresets() {
        val selected = CompositionPreset(125, "44")
        val other = CompositionPreset(150, "53")
        val crop = CompositionCrop(true, listOf(selected, other))
        val lens = LensProfile("35", "3").image {
            copy(compositionCrop = crop)
        }
        val secondLens = lens.copy(name = "85")
        val values = SettingsCatalog.initialState().values.copy(
            lensProfiles = listOf(lens, secondLens)
        )
        val remembered = mapOf("35" to selected, "85" to other)

        fun reconcile(config: CompositionCrop, selections: Map<String, CompositionPreset>):
            Map<String, CompositionPreset> {
            val edited = lens.image { copy(compositionCrop = config) }
            return values.copy(lensProfiles = listOf(edited, secondLens))
                .validCompositionSelections(selections, emptyList())
        }

        assertEquals(remembered, reconcile(crop.copy(
            presets = crop.presets.reversed()), remembered))
        assertEquals(remembered, reconcile(crop.copy(
            presets = listOf(selected, other.copy(label = "Changed"))), remembered))

        for (edited in listOf(
            crop.copy(enabled = false),
            crop.copy(presets = listOf(other)),
            crop.copy(presets = listOf(selected.copy(label = "Renamed"), other)),
            crop.copy(presets = listOf(selected.copy(factor100 = 130), other))
        )) {
            val cleared = reconcile(edited, remembered)
            assertEquals(mapOf("85" to other), cleared)
            assertEquals(cleared, reconcile(crop, cleared))
        }
    }

    @Test
    fun savedSelectionsMatchExactEnabledPresetRatherThanPosition() {
        val selected = CompositionPreset(105, "36.75")
        val other = CompositionPreset(150, "52.5")
        val lens = LensProfile("35", "3").image { copy(compositionCrop = CompositionCrop(true, listOf(other, selected))) }
        val values = SettingsCatalog.initialState().values.copy(lensProfiles = listOf(lens))
        val saved = mapOf("35" to selected, "removed" to other)
        assertEquals(mapOf("35" to selected), values.validCompositionSelections(saved, emptyList()))
        assertTrue(values.validCompositionSelections(mapOf("35" to selected.copy(label = "changed")), emptyList()).isEmpty())
        assertTrue(values.copy(lensProfiles = listOf(lens.copy(enabled = false)))
            .validCompositionSelections(saved, emptyList()).isEmpty())
    }
}

package com.rawr.camera.settings.architecture

import com.rawr.camera.settings.model.CompositionAppearance
import com.rawr.camera.settings.model.FramelineStyle
import com.rawr.camera.settings.model.LensProfile
import com.rawr.camera.settings.model.SettingsDestination
import com.rawr.camera.settings.model.SettingsSection
import com.rawr.camera.settings.model.moveLens
import com.rawr.camera.settings.model.newLensName
import com.rawr.camera.settings.model.removeLens
import com.rawr.camera.settings.model.setLensEnabled
import com.rawr.camera.settings.model.upsertLens
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class LensSettingsTest {
    private val a = LensProfile("14", "4")
    private val b = LensProfile("35", "3")
    private val c = LensProfile("85", "5")
    private val list = listOf(a, b, c)

    @Test
    fun moveReordersAndIgnoresOutOfRange() {
        assertEquals(listOf(b, c, a), list.moveLens(0, 2))
        assertEquals(listOf(c, a, b), list.moveLens(2, 0))
        assertEquals(list, list.moveLens(0, 3))
    }

    @Test
    fun lastEnabledLensStays() {
        val oneLeft = list.setLensEnabled(0, false).setLensEnabled(1, false)
        assertEquals(listOf(false, false, true), oneLeft.map { it.enabled })
        assertEquals(oneLeft, oneLeft.setLensEnabled(2, false))
        assertEquals(oneLeft, oneLeft.removeLens("85"))
        assertEquals(listOf("35", "85"), list.removeLens("14").map { it.name })
    }

    @Test
    fun upsertReplacesByOriginalNameOrAppends() {
        val renamed = list.upsertLens("35", b.copy(name = " UW "))
        assertEquals(listOf("14", "UW", "85"), renamed.map { it.name })
        assertEquals(listOf("14", "35", "85", "L1"), list.upsertLens(null, LensProfile("L1", "0")).map { it.name })
        assertEquals("L1", list.newLensName())
        assertEquals("L2", (list + LensProfile("l1", "0")).newLensName())
    }

    @Test
    fun lensEditorOpensFromLensAndBackReturnsThere() {
        val controller = PersistentSettingsController()
        controller.dispatch(OpenSection(SettingsSection.Capture))
        controller.dispatch(OpenSection(SettingsSection.Lens))
        controller.dispatch(OpenLensEditor("35"))
        assertEquals(SettingsDestination.LensEditor("35"), controller.state.value.presentation.destination)
        controller.dispatch(NavigateBack)
        assertEquals(SettingsDestination.Section(SettingsSection.Lens), controller.state.value.presentation.destination)
        controller.dispatch(NavigateBack)
        assertEquals(SettingsDestination.Section(SettingsSection.Capture), controller.state.value.presentation.destination)
    }

    @Test fun removeAndMoveGlobalAspectPresets() {
        val defaults = com.rawr.camera.settings.model.SettingsCatalog.initialState()
        val aspects = defaults.values.globalCompositionAspects.copy(selectedIndex = 2)
        val controller = PersistentSettingsController(initialState = defaults.copy(values =
            defaults.values.copy(globalCompositionAspects = aspects, lensProfiles = list)))
        controller.dispatch(MoveCompositionAspectPreset(1, 0))
        assertEquals(aspects.movePreset(1, 0), controller.state.value.values.globalCompositionAspects)
        controller.dispatch(RemoveCompositionAspectPreset(0))
        assertEquals(aspects.movePreset(1, 0).withoutPreset(0), controller.state.value.values.globalCompositionAspects)
        assertEquals(list, controller.state.value.values.lensProfiles)
    }

    @Test fun editingGlobalAspectPreservesCurrentSelectionAndLensProfiles() {
        val defaults = com.rawr.camera.settings.model.SettingsCatalog.initialState()
        val aspects = defaults.values.globalCompositionAspects.copy(selectedIndex = 2)
        val controller = PersistentSettingsController(initialState = defaults.copy(values =
            defaults.values.copy(globalCompositionAspects = aspects, lensProfiles = list)))
        val xpan = com.rawr.camera.settings.model.CompositionAspect(
            com.rawr.camera.settings.model.CompositionAspectChoice.XPan)
        controller.dispatch(SetCompositionAspectPreset(1, xpan))
        val edited = controller.state.value.values
        assertEquals(aspects.withPreset(1, xpan), edited.globalCompositionAspects)
        assertEquals(list, edited.lensProfiles)
        controller.dispatch(SetCompositionAspectPreset(1, xpan.copy(
            choice = com.rawr.camera.settings.model.CompositionAspectChoice.Custom, customWidth = 0)))
        assertEquals(edited, controller.state.value.values)
    }

    @Test
    fun compositionAppearanceIsGlobal() {
        val controller = PersistentSettingsController()
        val appearance = CompositionAppearance(style = FramelineStyle.Solid, dimPercent = 40)
        controller.dispatch(SetCompositionAppearance(appearance))
        controller.dispatch(SetLensProfiles(list))
        assertEquals(appearance, controller.state.value.values.compositionAppearance)
    }

    @Test
    fun hidingFramelinesRaisesDimmingWithoutRestoringAnOldValue() {
        val controller = PersistentSettingsController()
        val low = CompositionAppearance(style = FramelineStyle.Solid, dimPercent = 0)
        controller.dispatch(SetCompositionAppearance(low))
        assertEquals(low, controller.state.value.values.compositionAppearance)
        controller.dispatch(SetCompositionAppearance(low.copy(style = FramelineStyle.None)))
        val hidden = low.copy(style = FramelineStyle.None, dimPercent = 15)
        assertEquals(hidden, controller.state.value.values.compositionAppearance)
        controller.dispatch(SetCompositionAppearance(hidden.copy(dimPercent = 5)))
        assertEquals(hidden, controller.state.value.values.compositionAppearance)
        controller.dispatch(SetCompositionAppearance(hidden.copy(style = FramelineStyle.Solid)))
        assertEquals(hidden.copy(style = FramelineStyle.Solid), controller.state.value.values.compositionAppearance)
        controller.dispatch(SetCompositionAppearance(low))
        assertEquals(low, controller.state.value.values.compositionAppearance)
    }

    @Test
    fun compositionGridIsGlobalAndDefaultsToFullFrame() {
        val controller = PersistentSettingsController()
        assertEquals(false, controller.state.value.values.compositionGridInside)
        controller.dispatch(SetCompositionGridInside(true))
        controller.dispatch(SetLensProfiles(list))
        assertEquals(true, controller.state.value.values.compositionGridInside)
        controller.dispatch(SetCompositionGridInside(false))
        assertEquals(false, controller.state.value.values.compositionGridInside)
    }

    @Test
    fun setLensProfilesStoresAndResets() {
        val controller = PersistentSettingsController()
        controller.dispatch(SetLensProfiles(list))
        assertEquals(list, controller.state.value.values.lensProfiles)
        controller.dispatch(SetLensProfiles(null))
        assertNull(controller.state.value.values.lensProfiles)
    }
    @Test fun compositionMemoryDefaultsOffAndClearsSavedSelectionsWhenDisabled() {
        val defaults = com.rawr.camera.settings.model.SettingsCatalog.initialState()
        assertEquals(false, defaults.values.rememberCompositionSelections)
        val initial = defaults.copy(values = defaults.values.copy(rememberCompositionSelections = true,
            lastCompositionSelections = mapOf("35" to com.rawr.camera.settings.model.CompositionPreset(127, "44.5"))))
        val controller = PersistentSettingsController(initialState = initial)
        controller.dispatch(SetRememberCompositionSelections(false))
        assertEquals(false, controller.state.value.values.rememberCompositionSelections)
        assertEquals(emptyMap(), controller.state.value.values.lastCompositionSelections)
        controller.dispatch(SetRememberCompositionSelections(true))
        assertEquals(true, controller.state.value.values.rememberCompositionSelections)
    }
}

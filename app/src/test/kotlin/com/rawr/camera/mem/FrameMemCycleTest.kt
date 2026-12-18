package com.rawr.camera.mem

import com.rawr.camera.model.ExposureMode
import com.rawr.camera.model.FocusMode
import com.rawr.camera.model.WhiteBalanceMode
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class FrameMemCycleTest {
    private val slot = MemSlot(
        "STREET", ExposureMode.Auto, "ss:8000000", "iso:100", "ev:0",
        WhiteBalanceMode.Auto, 5000, 0, FocusMode.Af, 0f, "base", true, false
    )

    @Test fun cycleSkipsEmptyPlacesAndReturnsToOff() {
        val places = listOf(null, slot, null, slot, null)
        assertEquals(1, MemStore.nextSlot(places, null))
        assertEquals(3, MemStore.nextSlot(places, 1))
        assertNull(MemStore.nextSlot(places, 3))
        assertEquals(1, MemStore.nextSlot(places, null))
    }

    @Test fun noPlacesAndOnePlace() {
        assertNull(MemStore.nextSlot(emptyList(), null))
        assertNull(MemStore.nextSlot(List(5) { null }, null))
        val places = listOf(null, null, null, null, slot)
        assertEquals(4, MemStore.nextSlot(places, null))
        assertNull(MemStore.nextSlot(places, 4))
    }
}

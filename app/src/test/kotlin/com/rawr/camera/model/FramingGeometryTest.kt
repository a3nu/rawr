package com.rawr.camera.model

import org.junit.Assert.assertEquals
import org.junit.Test

class FramingGeometryTest {
    @Test fun allAspectsAndFactors() {
        for (aspect in PhotoAspect.entries) for (factor in listOf(100) + (105..200)) {
            val n = normalizedFramingRect(8000, 6000, aspect.num, aspect.den, factor)
            val expected = if (aspect.num == 0) 4.0/3 else aspect.num.toDouble()/aspect.den
            assertEquals(expected, (n.right-n.left)*8000/((n.bottom-n.top)*6000), 1e-10)
            assertEquals(1.0, n.left+n.right, 1e-10)
            assertEquals(1.0, n.top+n.bottom, 1e-10)
        }
    }
    @Test fun wideAndPortraitMirror() {
        val wide = normalizedFramingRect(8000, 6000, 16, 9, 150)
        val portrait = normalizedFramingRect(6000, 8000, 9, 16, 150)
        assertEquals(1.0/6, wide.left, 1e-10)
        assertEquals(.25, wide.top, 1e-10)
        assertEquals(wide.left, portrait.top, 1e-10)
        assertEquals(wide.top, portrait.left, 1e-10)
    }
}

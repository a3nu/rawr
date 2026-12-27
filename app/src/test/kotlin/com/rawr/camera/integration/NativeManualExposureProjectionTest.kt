package com.rawr.camera.integration

import com.rawr.camera.model.*
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class NativeManualExposureProjectionTest {
    private fun snapshot() = NativeCameraUiSnapshot(
        generation = 1, cameraId = "0", lensId = "main",
        sensitivityMin = 50, sensitivityMax = 25600,
        exposureTimeMinNs = 125000L, exposureTimeMaxNs = 8_000_000_000L,
        evMinSteps = -6, evMaxSteps = 6, evStep = 1.0 / 3.0,
        manualExposureSupported = true, shutterPrioritySupported = true, isoPrioritySupported = true,
        tapAfSupported = true, manualFocusSupported = true, focusDistanceReadoutTrustworthy = true,
        minimumFocusDistance = 10f, hyperfocalDistance = 0f,
        exposureMode = 1, semanticExposureMode = 1,
        focusMode = 0, whiteBalanceMode = 1, whiteBalanceTemperatureK = 5200, whiteBalanceTint = 0,
        manualWhiteBalanceSupported = true, supportedAwbModes = listOf(1),
        hasAutoWbGains = false, autoWbGainR = 1f, autoWbGainG = 1f, autoWbGainB = 1f,
        requestedExposureTimeNs = 200_000_000L, requestedSensitivity = 125, requestedEvSteps = 0,
        requestedManualFocusNormalized = 1f, appliedExposureTimeNs = 200_000_000L,
        appliedSensitivity = 125, appliedEvSteps = null, afState = null, appliedFocusDistance = null
    )

    @Test fun standardValuesHaveExactBackendRequestsAndFineGridRemains() {
        val projection = NativeCapabilityProjection.project(snapshot())
        assertEquals(125, projection.isoValues["iso:125"])
        assertEquals(200_000_000L, projection.shutterValuesNs["ss:200000000"])
        assertEquals(400_000_000L, projection.shutterValuesNs["ss:400000000"])
        val caps = projection.capabilities
        val fine = caps.iso.manualChoices!!.defaultIds
        assertFalse("iso:125" in fine) // The old 1/24-EV grid had ISO 126 instead.
        assertTrue("iso:126" in fine)
        assertTrue("iso:125" in caps.iso.manualChoices.thirdIds)
        assertTrue(caps.shutter.manualChoices!!.defaultIds.all { it in projection.shutterValuesNs })
        assertTrue(fine.all { it in projection.isoValues })
    }

    @Test fun preferenceDoesNotQuantizeAnExistingRequestEvenInDefault() {
        val snapshot = snapshot()
        val projection = NativeCapabilityProjection.project(snapshot)
        val cap = projection.capabilities
        val requested = ExposureControlState(ExposureMode.Manual, "ss:200000000", "iso:125", "ev:0")
        val current = CaptureUiState(cap).copy(exposureControl = requested)
        for (step in ManualExposureStep.entries) {
            val next = NativeExposurePresentation.project(
                current.copy(manualExposureStep = step), snapshot, projection, videoFpsChanged = false
            )
            assertEquals(requested, next.exposureControl)
        }
    }

    @Test fun videoShutterAnglesAndEvAreNotFiltered() {
        val projection = NativeCapabilityProjection.project(snapshot().copy(
            videoMode = true, shutterAngleChoices = listOf(NativeShutterAngleChoice(180.0, 16666667))
        ), 30)
        assertEquals(mapOf("ssa:180" to 16666667L), projection.shutterValuesNs)
        for (step in ManualExposureStep.entries) {
            assertFalse(projection.capabilities.shutter.usesStandardSteps(step))
            assertFalse(projection.capabilities.ev.usesStandardSteps(step))
        }
    }

    @Test fun telemetryRetainsTheExactAutoValueForTheFirstGesture() {
        val snapshot = snapshot().copy(appliedSensitivity = 124, appliedExposureTimeNs = 400_000_000L)
        val projection = NativeCapabilityProjection.project(snapshot)
        val current = CaptureUiState(projection.capabilities).copy(manualExposureStep = ManualExposureStep.Third)
        val projected = NativeExposurePresentation.project(current, snapshot, projection, false)
        assertEquals(124L, projected.exposureApplied.iso?.appliedValue)
        assertEquals(400_000_000L, projected.exposureApplied.shutter?.appliedValue)
        assertEquals("1/2.5", projected.exposureApplied.shutter?.displayLabel)
    }
}

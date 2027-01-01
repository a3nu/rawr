package com.rawr.camera.ui.viewfinder

import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.runtime.getValue
import androidx.compose.runtime.setValue
import com.rawr.camera.model.LongExposureUiState
import com.rawr.camera.model.Orientation
import com.rawr.camera.registerComposeTestActivity
import com.rawr.camera.ui.CaptureTheme
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w384dp-h800dp")
class CaptureStatusNoticeTest {
    init { registerComposeTestActivity() }

    @get:Rule val compose = createComposeRule()

    private fun show(exposure: LongExposureUiState) = compose.setContent {
        CaptureTheme {
            CaptureStatusNotice(exposure, holdActive = false, restoringPreview = false, stacked = true, orientation = Orientation.Portrait)
        }
    }

    private fun pressedNow(activeNs: Long, totalMs: Long) = LongExposureUiState(
        activeNs = activeNs, startMs = android.os.SystemClock.uptimeMillis(), totalMs = totalMs
    )

    @Test fun aBurstOfShortFramesHoldsStillWithoutASecondsCountdown() {
        // 1/300 s frames, a total only known frame by frame: the countdown used to jump.
        show(pressedNow(activeNs = 3_300_000L, totalMs = 3_000L))
        compose.onNodeWithText("Hold still").assertIsDisplayed()
    }

    @Test fun aLongExposureCountsDown() {
        show(pressedNow(activeNs = 2_000_000_000L, totalMs = 3_000L))
        compose.onNodeWithText(" s", substring = true).assertIsDisplayed()
    }

    @Test fun mfsrCountsItsFramesAndThenSaysThePhoneMayMove() {
        var holding by androidx.compose.runtime.mutableStateOf(true)
        compose.setContent {
            CaptureTheme {
                CaptureStatusNotice(LongExposureUiState(), holdActive = holding, restoringPreview = false, stacked = true,
                    orientation = Orientation.Portrait, holdCount = if (holding) "5/12" else "", frameSetTaken = !holding)
            }
        }
        compose.onNodeWithText("Hold still · 5/12").assertIsDisplayed()
        holding = false
        compose.onNodeWithText("Captured · OK to move").assertIsDisplayed()
    }
}

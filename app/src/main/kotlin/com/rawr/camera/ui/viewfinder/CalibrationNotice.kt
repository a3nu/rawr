package com.rawr.camera.ui.viewfinder

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.rawr.camera.architecture.CaptureDispatch
import com.rawr.camera.architecture.SelectLens
import com.rawr.camera.i18n.tr
import com.rawr.camera.integration.CalibrationFeedback
import com.rawr.camera.integration.HotPixelCalibration
import com.rawr.camera.integration.calibrationFeedback
import com.rawr.camera.model.CaptureUiState
import com.rawr.camera.ui.ViewfinderTextStyle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext

/** No polling in normal shooting; the attempt's nonce scopes the UI to one press.
 *  All native results are read off the UI thread without touching the map file. */
@Composable
internal fun CalibrationNotice(state: CaptureUiState, dispatch: CaptureDispatch, modifier: Modifier) {
    val attempt by HotPixelCalibration.attempt.collectAsStateWithLifecycle()
    val current = attempt
    var visible by remember { mutableStateOf(false) }
    var shown by remember { mutableStateOf<CalibrationFeedback?>(null) }
    LaunchedEffect(current?.nonce, state.capabilities.lenses) {
        if (current != null && !current.pressed && state.capabilities.lenses.any { it.id == current.lens }
            && HotPixelCalibration.claimLensSelection(current.nonce)) {
            if (state.selectedLensId != current.lens) dispatch(SelectLens(current.lens))
        }
    }
    LaunchedEffect(current) {
        if (current == null) {
            visible = false
            return@LaunchedEffect
        }
        while (true) {
            val status = withContext(Dispatchers.IO) { runCatching { HotPixelCalibration.progress(current.nonce) }.getOrDefault("result=failed") }
            val feedback = calibrationFeedback(status, current.lens, current.pressed)
            shown = feedback
            visible = true
            if (feedback.durationMs > 0L) {
                delay(feedback.durationMs)
                visible = false
                HotPixelCalibration.dismiss(current.nonce)
                break
            }
            delay(250)
        }
    }
    val message = shown
    AnimatedVisibility(
        visible = visible && message != null,
        modifier = modifier,
        enter = fadeIn(tween(100)),
        exit = fadeOut(tween(350))
    ) {
        if (message != null) Column(
            Modifier.widthIn(max = 310.dp)
                .background(Color.Black.copy(alpha = .82f), RoundedCornerShape(12.dp))
                .padding(horizontal = 12.dp, vertical = 8.dp)
                .testTag("capture_hot_pixel_calibration_notice"),
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            Text(tr(message.title), color = Color.White, fontSize = 15.sp,
                style = ViewfinderTextStyle, textAlign = TextAlign.Center)
            Text(tr(message.detail), color = Color.White, fontSize = 13.sp,
                style = ViewfinderTextStyle, textAlign = TextAlign.Center)
            if (current != null && !current.pressed && message.durationMs == 0L) {
                TextButton(
                    onClick = { HotPixelCalibration.cancel() },
                    modifier = Modifier.testTag("capture_hot_pixel_calibration_cancel")
                ) { Text(tr("Cancel"), color = Color.White) }
            }
        }
    }
}

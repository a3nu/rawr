package com.rawr.camera.settings.ui

import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.positionInRoot
import com.rawr.camera.settings.model.SettingsScrollTarget
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.first
import kotlin.math.roundToInt

internal data class SettingsAnchorRequest(
    val target: SettingsScrollTarget,
    val onConsumed: () -> Unit
)

internal val LocalSettingsAnchorRequest =
    compositionLocalOf<SettingsAnchorRequest?> { null }

internal val LocalSettingsAnchorScroll =
    compositionLocalOf<SettingsAnchorScroll?> { null }

internal class SettingsAnchorScroll(
    val target: SettingsScrollTarget,
    private val scrollState: ScrollState
) {
    private var viewportTop by mutableStateOf<Float?>(null)
    private var targetContentTop by mutableStateOf<Float?>(null)

    val viewportModifier: Modifier
        get() = Modifier.onGloballyPositioned {
            viewportTop = it.positionInRoot().y
        }

    val targetModifier: Modifier
        get() = Modifier.onGloballyPositioned {
            targetContentTop =
                it.positionInRoot().y + scrollState.value
        }

    suspend fun scrollToTarget() {
        val offset = snapshotFlow {
            val viewport = viewportTop
            val content = targetContentTop
            val max = scrollState.maxValue

            if (viewport != null && content != null &&
                max != Int.MAX_VALUE) {
                (content - viewport).roundToInt().coerceIn(0, max)
            } else null
        }.filterNotNull().first()

        scrollState.scrollTo(offset)
    }
}

@Composable
internal fun rememberSettingsAnchorScroll(
    request: SettingsAnchorRequest?,
    scrollState: ScrollState
): SettingsAnchorScroll? {
    val anchor = remember(request?.target, scrollState) {
        request?.let { SettingsAnchorScroll(it.target, scrollState) }
    }

    LaunchedEffect(anchor) {
        if (anchor != null && request != null) {
            anchor.scrollToTarget()
            request.onConsumed()
        }
    }

    return anchor
}

@Composable
internal fun SettingsAnchor(
    target: SettingsScrollTarget,
    content: @Composable () -> Unit
) {
    val anchor = LocalSettingsAnchorScroll.current
    val modifier = if (anchor?.target == target) {
        anchor.targetModifier
    } else Modifier

    Column(Modifier.fillMaxWidth().then(modifier)) {
        content()
    }
}

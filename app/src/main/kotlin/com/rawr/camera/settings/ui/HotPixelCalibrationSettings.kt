package com.rawr.camera.settings.ui

import android.content.Context
import android.content.ContextWrapper
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.unit.dp
import com.rawr.camera.i18n.tr
import com.rawr.camera.integration.HotPixelCalibration
import com.rawr.camera.integration.calibrationRestriction
import com.rawr.camera.settings.SettingsActivity
import com.rawr.camera.settings.model.LensProfile
import com.rawr.camera.storage.PickFile
import com.rawr.camera.storage.launchPicker
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

private fun Context.settingsActivity(): SettingsActivity? = when (this) {
    is SettingsActivity -> this
    is ContextWrapper -> baseContext.settingsActivity()
    else -> null
}

/** Map names are management labels, never a claim of runtime compatibility.
 *  Native still matches the complete, unchanged RAW-route fingerprint. */
@Composable
internal fun LensCalibrationRow(lens: LensProfile, saved: Boolean) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var open by remember(lens.name) { mutableStateOf(false) }
    var confirmClear by remember(lens.name) { mutableStateOf(false) }
    var busy by remember { mutableStateOf(false) }
    var refresh by remember { mutableIntStateOf(0) }
    var maps by remember(lens.name) { mutableStateOf<List<HotPixelCalibration.SavedMap>?>(null) }
    var loaded by remember(lens.name) { mutableStateOf(false) }
    var error by remember(lens.name) { mutableStateOf<String?>(null) }
    val attempt by HotPixelCalibration.attempt.collectAsState()
    val restriction = calibrationRestriction(lens)
    LaunchedEffect(lens.name, refresh, open) {
        maps = withContext(Dispatchers.IO) {
            runCatching { HotPixelCalibration.maps(context).filter { it.lens == lens.name } }.getOrNull()
        }
        loaded = true
    }

    fun perform(action: suspend () -> Unit) {
        if (busy) return
        busy = true
        error = null
        scope.launch {
            try {
                withContext(Dispatchers.IO) { action() }
                refresh++
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                error = e.message ?: "Calibration operation failed"
            } finally {
                busy = false
            }
        }
    }

    val summary = when {
        !saved -> tr("Save lens changes first")
        restriction != null -> tr(restriction.summary)
        !loaded -> tr("Checking saved maps…")
        maps == null -> tr("Saved maps unavailable")
        maps.orEmpty().isEmpty() -> tr("Not calibrated")
        maps.orEmpty().size == 1 -> tr("Saved calibration") + " · " + maps.orEmpty().first().sites + " " + tr("sites")
        else -> maps.orEmpty().size.toString() + " " + tr("saved maps")
    }
    SettingsRow(
        title = "Hot pixel calibration",
        value = summary,
        supportingText = restriction?.explanation ?: "Used automatically when the RAW capture configuration matches.",
        // Do not arm unsupported profiles. Retain access to clearing old maps
        // if the lens configuration changed after a successful calibration.
        enabled = saved && (restriction == null || !maps.isNullOrEmpty()),
        testTag = SettingsTestTags.row("LensEditor", "hot_pixel_calibration"),
        onClick = { open = true }
    )
    if (open) AlertDialog(
        onDismissRequest = { if (!busy) open = false },
        title = { Text(tr("Hot pixel calibration") + " · " + lens.name) },
        text = {
            Column(Modifier.heightIn(max = 400.dp).verticalScroll(rememberScrollState())) {
                Text(summary)
                maps.orEmpty().forEach { m ->
                    Text(m.label + " · ${m.width} × ${m.height} · ${m.sites} " + tr("sites"))
                }
                Text(tr("Saved maps are used only for a matching sensor and RAW configuration. Changing the lens configuration may require a new calibration."))
                if (restriction != null) Text(tr(restriction.explanation))
                else Text(tr("Set a high ISO, cover this lens completely, then press the shutter once. Calibration requests six RAW frames automatically, independent of multiframe and output settings. Keep the lens covered until the result appears. Avoid torch illumination. No photos or RAW dumps are saved."))
                if (!lens.enabled) Text(tr("Enable this lens before calibrating."))
                if (loaded && maps == null) Text(tr("Restore or clear the unavailable map bundle under Sensor calibration maps before calibrating."))
                if (attempt != null && attempt?.pressed == false) {
                    TextButton(
                        enabled = !busy,
                        modifier = Modifier.testTag("hot_pixel_calibration_cancel"),
                        onClick = { HotPixelCalibration.cancel() }
                    ) { Text(tr("Cancel armed calibration")) }
                }
                TextButton(
                    enabled = !busy && !maps.isNullOrEmpty(),
                    modifier = Modifier.testTag("hot_pixel_calibration_clear_lens"),
                    onClick = { confirmClear = true }
                ) { Text(tr("Clear calibration")) }
                error?.let { Text(tr(it)) }
            }
        },
        confirmButton = {
            TextButton(
                enabled = !busy && saved && restriction == null && lens.enabled && loaded && maps != null && context.settingsActivity() != null,
                modifier = Modifier.testTag("hot_pixel_calibration_arm"),
                onClick = {
                    if (!busy) {
                        busy = true
                        error = null
                        scope.launch {
                            try {
                                val armed = withContext(Dispatchers.IO) { HotPixelCalibration.arm(context, lens.name) }
                                if (armed) {
                                    open = false
                                    context.settingsActivity()?.returnToCapture()
                                } else error = "Calibration is already armed or running. Cancel it or wait."
                            } catch (e: CancellationException) {
                                throw e
                            } catch (e: Exception) {
                                error = e.message ?: "Calibration could not be armed"
                            } finally {
                                busy = false
                            }
                        }
                    }
                }
            ) { Text(tr(if (maps.isNullOrEmpty()) "Calibrate" else "Recalibrate")) }
        },
        dismissButton = {
            TextButton(enabled = !busy, modifier = Modifier.testTag("hot_pixel_calibration_close"), onClick = { open = false }) { Text(tr("Close")) }
        }
    )
    if (confirmClear) AlertDialog(
        onDismissRequest = { confirmClear = false },
        title = { Text(tr("Clear lens calibration?")) },
        text = { Text(tr("Delete all saved calibration maps for") + " " + lens.name + ". " + tr("Other lenses are not affected.")) },
        confirmButton = {
            TextButton(modifier = Modifier.testTag("hot_pixel_calibration_confirm"), onClick = {
                confirmClear = false
                perform { check(HotPixelCalibration.clearLens(context, lens.name)) { "Unable to clear maps; cancel any calibration first" } }
            }) { Text(tr("Clear")) }
        },
        dismissButton = {
            TextButton(modifier = Modifier.testTag("hot_pixel_calibration_dismiss_confirm"), onClick = { confirmClear = false }) { Text(tr("Cancel")) }
        }
    )
}

/** Device-bound backup management, separate from ordinary lens profile JSON. */
@Composable
internal fun CalibrationMapManagementRow() {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var open by remember { mutableStateOf(false) }
    var confirm by remember { mutableStateOf<String?>(null) }
    var busy by remember { mutableStateOf(false) }
    var refresh by remember { mutableIntStateOf(0) }
    var maps by remember { mutableStateOf<List<HotPixelCalibration.SavedMap>?>(null) }
    var loaded by remember { mutableStateOf(false) }
    var feedback by remember { mutableStateOf<String?>(null) }
    fun perform(success: String, action: suspend () -> Unit) {
        if (busy) return
        busy = true
        feedback = null
        scope.launch {
            try {
                withContext(Dispatchers.IO) { action() }
                feedback = success
                refresh++
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                feedback = e.message ?: "Calibration operation failed"
            } finally {
                busy = false
            }
        }
    }
    val importer = rememberLauncherForActivityResult(PickFile()) { uri ->
        if (uri != null) perform("Calibration maps imported") {
            check(HotPixelCalibration.importMaps(context, uri)) {
                "Import rejected. The backup must match this device and firmware. Cancel any calibration first."
            }
        }
    }
    val exporter = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/octet-stream")) { uri ->
        if (uri != null) perform("Calibration maps exported") { HotPixelCalibration.export(context, uri) }
    }
    LaunchedEffect(open, refresh) {
        if (open) {
            maps = withContext(Dispatchers.IO) { runCatching { HotPixelCalibration.maps(context) }.getOrNull() }
            loaded = true
        }
    }
    SettingsRow(
        title = "Sensor calibration maps",
        supportingText = "Back up or restore the device's saved maps.",
        testTag = SettingsTestTags.row("Lens", "hot_pixel_maps"),
        onClick = { open = true }
    )
    if (open) AlertDialog(
        onDismissRequest = { if (!busy) open = false },
        title = { Text(tr("Sensor calibration maps")) },
        text = {
            Column(Modifier.heightIn(max = 400.dp).verticalScroll(rememberScrollState())) {
                Text(when {
                    !loaded -> tr("Checking saved maps…")
                    maps == null -> tr("Saved maps unavailable")
                    maps.orEmpty().isEmpty() -> tr("No saved calibration maps")
                    else -> maps.orEmpty().size.toString() + " " + tr("saved maps")
                })
                maps.orEmpty().forEach { m ->
                    Text("${m.label} · ${m.width} × ${m.height} · ${m.sites} " + tr("sites"))
                }
                Text(tr("Calibrate or clear individual lenses in their lens profiles. Maps are device-specific and not included in lens profile files."))
                TextButton(enabled = !busy && !maps.isNullOrEmpty(), modifier = Modifier.testTag("hot_pixel_calibration_export"), onClick = {
                    runCatching { exporter.launch("RAWR-hot-pixel-maps.bin") }.onFailure { feedback = "No file creation picker available" }
                }) { Text(tr("Export maps")) }
                TextButton(enabled = !busy, modifier = Modifier.testTag("hot_pixel_calibration_import"), onClick = { confirm = "import" }) { Text(tr("Import maps")) }
                TextButton(enabled = !busy && loaded && (maps == null || maps.orEmpty().isNotEmpty()), modifier = Modifier.testTag("hot_pixel_calibration_clear_all"), onClick = { confirm = "clear" }) { Text(tr("Clear all maps")) }
                feedback?.let { Text(tr(it)) }
            }
        },
        confirmButton = {
            TextButton(enabled = !busy, modifier = Modifier.testTag("hot_pixel_calibration_close"), onClick = { open = false }) { Text(tr("Close")) }
        }
    )
    if (confirm != null) AlertDialog(
        onDismissRequest = { confirm = null },
        title = { Text(tr(if (confirm == "clear") "Clear all calibration maps?" else "Replace calibration maps?")) },
        text = { Text(tr(if (confirm == "clear") "This deletes every saved map on this installation. Export first if you want a backup."
            else "Import replaces every saved map. Only a valid backup from this device, signing identity and firmware is accepted.")) },
        confirmButton = {
            TextButton(modifier = Modifier.testTag("hot_pixel_calibration_confirm"), onClick = {
                val choice = confirm
                confirm = null
                if (choice == "clear") perform("Calibration maps cleared") {
                    check(HotPixelCalibration.clear(context)) { "Unable to clear maps; cancel any calibration first" }
                } else importer.launchPicker(context, arrayOf("application/octet-stream", "*/*"))
            }) { Text(tr("Confirm")) }
        },
        dismissButton = {
            TextButton(modifier = Modifier.testTag("hot_pixel_calibration_dismiss_confirm"), onClick = { confirm = null }) { Text(tr("Cancel")) }
        }
    )
}

package com.rawr.camera.integration

import android.content.Context
import android.net.Uri
import android.os.Build
import android.provider.Settings
import java.io.ByteArrayOutputStream
import java.security.MessageDigest
import java.util.UUID
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow

internal object HotPixelCalibrationNative {
    init { System.loadLibrary("rawrcam_native") }
    external fun armNative(dir: String, device: String, nonce: String, lens: String): Boolean
    external fun rejectNative(nonce: String, reason: String)
    external fun cancelNative()
    external fun progressNative(nonce: String): String?
    external fun summariesNative(dir: String, device: String): Array<String>?
    external fun clearLensNative(dir: String, device: String, lens: String): Boolean
    external fun exportNative(dir: String, device: String): ByteArray?
    external fun importNative(dir: String, device: String, data: ByteArray): Boolean
    external fun clearNative(dir: String, device: String): Boolean
}

// Explicit one-press, process-local intent. Never learned from ordinary photographs
// or journal replay. The native store independently checks the nonce and expiry.
internal object HotPixelCalibration {
    private const val MAX_BYTES = 8 * 1024 * 1024
    data class Attempt(val nonce: String, val lens: String, val armedAt: Long, val pressed: Boolean = false)
    data class SavedMap(val lens: String, val label: String, val width: Int, val height: Int, val sites: Int)

    private val active = MutableStateFlow<Attempt?>(null)
    val attempt = active.asStateFlow()
    private var selectedNonce: String? = null

    @android.annotation.SuppressLint("HardwareIds")
    fun device(context: Context): String {
        val id = Settings.Secure.getString(context.contentResolver, Settings.Secure.ANDROID_ID)
        require(!id.isNullOrBlank() && Build.FINGERPRINT.isNotBlank()) { "Device identity unavailable" }
        // Never persist the actual Android ID. Bind to the same device, signing key, user and firmware.
        val bytes = MessageDigest.getInstance("SHA-256")
            .digest(("rawr-hot-pixel-v1:" + id + ":" + Build.FINGERPRINT).toByteArray(Charsets.UTF_8))
        return bytes.joinToString("") { "%02x".format(it.toInt() and 255) }
    }
    @Synchronized fun arm(context: Context, lens: String): Boolean {
        val nonce = UUID.randomUUID().toString()
        val ok = HotPixelCalibrationNative.armNative(context.filesDir.absolutePath, device(context), nonce, lens)
        if (ok) active.value = Attempt(nonce, lens, android.os.SystemClock.elapsedRealtime())
        return ok
    }
    @Synchronized fun take(): String? {
        val current = active.value ?: return null
        // Even an expired-but-still-visible arm consumes its next press:
        // calibration admission checks the native expiry before acquisition.
        if (current.pressed) return null
        active.value = current.copy(pressed = true)
        return current.nonce
    }
    @Synchronized fun claimLensSelection(nonce: String): Boolean {
        val current = active.value ?: return false
        if (current.nonce != nonce || current.pressed || selectedNonce == nonce ||
            android.os.SystemClock.elapsedRealtime() - current.armedAt >= 180_000L) return false
        selectedNonce = nonce
        return true
    }
    @Synchronized fun dismiss(nonce: String) {
        if (active.value?.nonce == nonce) active.value = null
    }
    @Synchronized fun cancel() {
        if (active.value?.pressed == true) return
        HotPixelCalibrationNative.cancelNative()
        active.value = null
    }
    fun reject(nonce: String?, reason: String) {
        if (nonce != null) HotPixelCalibrationNative.rejectNative(nonce, reason)
    }
    fun progress(nonce: String): String =
        HotPixelCalibrationNative.progressNative(nonce) ?: "result=failed"
    fun maps(context: Context): List<SavedMap> {
        val fields = HotPixelCalibrationNative.summariesNative(context.filesDir.absolutePath, device(context))
            ?: error("Saved maps unavailable")
        require(fields.size % 5 == 0)
        return fields.toList().chunked(5).map { SavedMap(it[0], it[1], it[2].toInt(), it[3].toInt(), it[4].toInt()) }
    }
    fun clearLens(context: Context, lens: String): Boolean =
        HotPixelCalibrationNative.clearLensNative(context.filesDir.absolutePath, device(context), lens)
    fun clear(context: Context): Boolean =
        HotPixelCalibrationNative.clearNative(context.filesDir.absolutePath, device(context))
    fun export(context: Context, uri: Uri) {
        val data = HotPixelCalibrationNative.exportNative(context.filesDir.absolutePath, device(context))
            ?: error("Calibration maps unavailable")
        (context.contentResolver.openOutputStream(uri, "wt") ?: error("Unable to write file")).use { it.write(data) }
    }
    fun importMaps(context: Context, uri: Uri): Boolean {
        val bytes = (context.contentResolver.openInputStream(uri) ?: error("Unable to open file")).use { input ->
            val output = ByteArrayOutputStream()
            val chunk = ByteArray(8192)
            while (true) {
                val n = input.read(chunk)
                if (n < 0) break
                if (n == 0) error("Unable to read file")
                require(output.size() <= MAX_BYTES - n) { "Calibration file too large" }
                output.write(chunk, 0, n)
            }
            output.toByteArray()
        }
        return HotPixelCalibrationNative.importNative(context.filesDir.absolutePath, device(context), bytes)
    }
}

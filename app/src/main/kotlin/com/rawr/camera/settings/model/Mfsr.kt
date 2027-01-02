package com.rawr.camera.settings.model

import kotlin.math.ceil
import kotlin.math.max

/**
 * MFSR, the super resolution merge (native/multiframe/merge_mfsr): its settings, which lenses it runs on, and how many
 * frames it takes. The count always follows the scene ([mfsrAutoFrames]): there is no setting for it.
 */
enum class MfsrScale(val scaleX2: Int, val label: String) {
    X1(2, "1×"),
    X15(3, "1.5×"),
    X2(4, "2×")
}

/** What becomes of things that move while the frames are taken. [wire] is the engine's number for it. */
enum class MfsrMotion(val wire: Int, val label: String) {
    Freeze(0, "Freeze"),
    Blur(1, "Blur"),
    Remove(2, "Remove");

    /**
     * Least time between two frames. Remove sees past something moving only when most frames show what is behind it, so
     * its frames are spread over seconds.
     */
    val spacingMs: Long get() = if (this == Remove) 250L else 0L

    /** Fewest frames the mode asks for: a trail without gaps, or enough to outvote what passes. */
    val leastFrames: Int get() = when (this) {
        Freeze -> 0
        Blur -> 28
        Remove -> 16
    }
}

data class MfsrSettings(
    /** Output width and height over the sensor's. The photo always shows the lens's whole view. */
    val scale: MfsrScale = MfsrScale.X15,
    val motion: MfsrMotion = MfsrMotion.Freeze,
    /** Collect after the press and leave out soft or drifted frames. */
    val strict: Boolean = false,
    /** Show the phone's drift in the viewfinder while collecting after the press. */
    val guide: Boolean = false
) {
    /** The frames come after the press instead of from the ones already in memory. */
    val collectsAfterPress: Boolean get() = strict || guide || motion != MfsrMotion.Freeze

    companion object {
        /** Frames when the camera reports nothing about the scene. */
        const val DEFAULT_FRAMES = 12
    }
}

/** Sensor pixels of the 12 MP class; a camera's 48/50 MP output is above it. */
private val MFSR_PIXELS = 10_000_000L..16_000_000L

/**
 * Whether MFSR runs on this lens: in-sensor zoom lenses, and lenses with no 48/50 MP output. The lens profile decides
 * (`image.superResolution`); a saved copy of a built-in lens from before that flag follows the built-in one, and any
 * other lens qualifies as a 12 MP lens whose camera has no larger output in the app.
 */
fun mfsrRunsOn(lens: LensProfile, lenses: List<LensProfile>, deviceDefaults: List<LensProfile>): Boolean {
    lens.image.superResolution?.let { return it }
    deviceDefaults.firstOrNull { it.name.equals(lens.name, ignoreCase = true) && it.camera == lens.camera }
        ?.image?.superResolution?.let { return it }
    fun pixels(choice: RawStreamChoice) = choice.width.toLong() * choice.height
    fun largest(l: LensProfile) = maxOf(pixels(l.streams.raw.choice), l.streams.photo?.let { pixels(it.choice) } ?: 0L)
    // Zero is the camera's default RAW size, which is the 12 MP one.
    return lens.streams.photo == null && pixels(lens.streams.raw.choice).let { it == 0L || it in MFSR_PIXELS } &&
        (lenses + deviceDefaults).none { it.camera.id == lens.camera.id && largest(it) > MFSR_PIXELS.last }
}

/** The lens in use; null when the settings hold none. */
fun SettingsValues.lensInUse(deviceDefaults: List<LensProfile>): LensProfile? =
    effectiveLensProfiles(deviceDefaults).filter { it.enabled }.let { all -> all.firstOrNull { it.name == lastLensId } ?: all.firstOrNull() }

/** MFSR is on and selected, for photos. */
val SettingsValues.mfsrSelected: Boolean
    get() = experimentalMultiframeEnabled && multiframeTuning.mergeAlgorithm == MultiframeMergeAlgorithm.Mfsr

/** MFSR makes the next photo: selected, on a lens it runs on. */
fun SettingsValues.mfsrActive(deviceDefaults: List<LensProfile>): Boolean =
    mfsrSelected && lensInUse(deviceDefaults)?.let { mfsrRunsOn(it, effectiveLensProfiles(deviceDefaults), deviceDefaults) } == true

/**
 * The settings a capture runs with: Rexture where MFSR is selected but the lens is not one of its own. [shownLensId] is
 * the lens the viewfinder shows; the saved choice can lag behind it or name a lens that is gone.
 */
fun SettingsValues.withMergeForLens(deviceDefaults: List<LensProfile>, shownLensId: String? = lastLensId): SettingsValues =
    if (!mfsrSelected || copy(lastLensId = shownLensId?.takeIf { it.isNotEmpty() } ?: lastLensId).mfsrActive(deviceDefaults)) this
    else copy(multiframeTuning = multiframeTuning.copy(mergeAlgorithm = MultiframeMergeAlgorithm.Rexture))

/** What the camera reports at the press, for [mfsrAutoFrames]. Unknown values are 0. */
data class MfsrScene(
    /** Noise of one frame at mid grey, as a fraction of white. */
    val noiseSigma: Float = 0f,
    /** Typical movement between two frames in sensor pixels, from the gyroscope. */
    val movementPx: Float = 0f,
    /** Most frames the free memory allows. */
    val memoryFrames: Int = MAX_BURST_FRAMES
)

/** Noise the merged photo aims for at mid grey; cleaner than this is hardly visible. */
private const val TARGET_SIGMA = 0.003f

/** Below this movement (pixels per frame) more frames are needed to cover the positions between pixels. */
private const val STEADY_PX = 0.5f

/** Below this the phone is on a tripod: no number of frames adds positions, so only noise counts. */
private const val STILL_PX = 0.05f

/**
 * Frames for the scene: enough to bring the noise down to [TARGET_SIGMA] and to cover the sub-pixel positions the scale
 * needs, within the memory. Hand movement is random, so a steadier hand needs more frames for the same cover.
 */
fun mfsrAutoFrames(scale: MfsrScale, scene: MfsrScene, motion: MfsrMotion = MfsrMotion.Freeze): Int {
    val cover = when (scale) {
        MfsrScale.X1 -> 6
        MfsrScale.X15 -> 8
        MfsrScale.X2 -> 12
    }
    val steady = scene.movementPx > STILL_PX && scene.movementPx < STEADY_PX
    val forDetail = if (steady) minOf(20f, cover * STEADY_PX / scene.movementPx).toInt() else cover
    val ratio = scene.noiseSigma / TARGET_SIGMA
    val forNoise = if (scene.noiseSigma > 0f) ceil(ratio * ratio).toInt() else MfsrSettings.DEFAULT_FRAMES
    return maxOf(forDetail, forNoise, motion.leastFrames).coerceAtMost(minOf(MAX_BURST_FRAMES, scene.memoryFrames)).coerceAtLeast(2)
}

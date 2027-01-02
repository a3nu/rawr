package com.rawr.camera.integration

import com.rawr.camera.settings.model.MfsrScene
import com.rawr.camera.settings.model.MfsrSettings
import com.rawr.camera.settings.model.mfsrAutoFrames
import kotlin.math.abs
import kotlin.math.hypot
import kotlin.math.max
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

/** One live RAW frame seen after the press; [timestampNs] is the start of its exposure on the camera's clock. */
data class CollectedFrame(val timestampNs: Long, val exposureNs: Long, val iso: Int)

/** What the camera reports for MFSR; 0 where unknown. */
data class MfsrOptics(val noiseSigma: Float, val focalPx: Float, val shortSidePx: Float, val memoryFrames: Int)

/** Where the camera points, as an image shift in sensor pixels (right and down are positive). */
data class Pointing(val x: Float, val y: Float) {
    operator fun minus(o: Pointing) = Pointing(x - o.x, y - o.y)
    val length: Float get() = hypot(x, y)
}

/** The gyroscope's rotation added up over the last seconds, read back at any time in between. Not thread-safe. */
class MotionPath(private val capacity: Int = 8192) {
    private val times = LongArray(capacity)
    private val yaw = FloatArray(capacity)
    private val pitch = FloatArray(capacity)
    private var size = 0
    private var next = 0

    /** A gyroscope reading in rad/s around the phone's x (right) and y (up) axes. */
    fun add(timeNs: Long, rateX: Float, rateY: Float) {
        val last = if (size == 0) -1 else (next + capacity - 1) % capacity
        val dt = if (last < 0) 0f else (timeNs - times[last]) / 1e9f
        if (dt < 0f) return
        // After a gap the path starts over: the turn in between is unknown.
        if (dt > MAX_GAP_S) size = 0
        val connected = size > 0
        times[next] = timeNs
        // Turning around y (up) points the camera left, around x (right) points it up.
        yaw[next] = (if (connected) yaw[last] else 0f) - (if (connected) rateY * dt else 0f)
        pitch[next] = (if (connected) pitch[last] else 0f) - (if (connected) rateX * dt else 0f)
        next = (next + 1) % capacity
        if (size < capacity) size++
    }

    private fun index(i: Int) = (next + capacity - size + i) % capacity

    /** Null outside the recorded span. A time just after the newest reading takes that reading. */
    fun at(timeNs: Long, focalPx: Float): Pointing? {
        if (size == 0 || timeNs < times[index(0)]) return null
        val newest = index(size - 1)
        if (timeNs >= times[newest])
            return if (timeNs - times[newest] <= MAX_GAP_S * 1e9f) Pointing(yaw[newest] * focalPx, pitch[newest] * focalPx) else null
        var lo = 0
        var hi = size - 1
        while (hi - lo > 1) {
            val mid = (lo + hi) / 2
            if (times[index(mid)] <= timeNs) lo = mid else hi = mid
        }
        val a = index(lo)
        val b = index(hi)
        val span = times[b] - times[a]
        val f = if (span > 0) (timeNs - times[a]).toFloat() / span else 0f
        return Pointing((yaw[a] + (yaw[b] - yaw[a]) * f) * focalPx, (pitch[a] + (pitch[b] - pitch[a]) * f) * focalPx)
    }

    /** Furthest the camera pointed from where the span started: the blur of a frame exposed over it. */
    fun excursion(fromNs: Long, toNs: Long, focalPx: Float): Float? {
        val start = at(fromNs, focalPx) ?: return null
        var most = ((at(toNs, focalPx) ?: return null) - start).length
        for (i in 0 until size) {
            val t = times[index(i)]
            if (t in fromNs..toNs) most = max(most, (Pointing(yaw[index(i)] * focalPx, pitch[index(i)] * focalPx) - start).length)
        }
        return most
    }

    /** Typical movement between frames [stepNs] apart over the last [frames] of them; 0 when unknown. */
    fun movement(untilNs: Long, stepNs: Long, frames: Int, focalPx: Float): Float {
        val steps = (0 until frames).mapNotNull { i ->
            val a = at(untilNs - (i + 1) * stepNs, focalPx)
            val b = at(untilNs - i * stepNs, focalPx)
            if (a == null || b == null) null else (b - a).length
        }
        return if (steps.isEmpty()) 0f else steps.sorted()[steps.size / 2]
    }

    /**
     * Whether the phone settled only just now: most of the last [frames] frames, [stepNs] apart, moved far more than the
     * newest ones. Compared with the phone's own calm, so a lens with a long reach is not held to a wide one's standard.
     */
    fun settledJustNow(untilNs: Long, stepNs: Long, frames: Int, focalPx: Float): Boolean {
        if (frames < 2 * CALM_FRAMES) return false
        val calm = movement(untilNs, stepNs, CALM_FRAMES, focalPx)
        val limit = max(MOVING_PX, 3 * calm)
        val moving = (CALM_FRAMES until frames).count { i ->
            val a = at(untilNs - (i + 1) * stepNs, focalPx)
            val b = at(untilNs - i * stepNs, focalPx)
            a != null && b != null && (b - a).length > limit
        }
        return 2 * moving > frames
    }

    private companion object {
        const val MAX_GAP_S = 0.2f
        const val CALM_FRAMES = 3
        /** Movement between two frames that never counts as unsteady, in sensor pixels. */
        const val MOVING_PX = 4f
    }
}

/** How far the framing may drift from the press, as a part of the image's short side. */
private const val DRIFT_LIMIT = 0.12f

/** A frame may blur this much more than the typical one, and always up to [BLUR_FLOOR_PX]. */
private const val BLUR_RATIO = 1.6f
private const val BLUR_FLOOR_PX = 0.5f

/** Fewest frames worth reconstructing from; filled from the best of the rest when too few pass. */
private const val MIN_FRAMES = 4

/** The frame ring keeps 30; a burst never waits past what it can still hold. */
private const val MAX_ATTEMPTS = 28

/** Decides which frames of a post-press burst MFSR gets. Pure: times are on the gyroscope's clock. */
class MfsrFramePicker(
    private val target: Int,
    private val strict: Boolean,
    private val optics: MfsrOptics,
    private val spacingMs: Long = 0L
) {
    val attempts: Int = if (strict) (2 * target).coerceAtMost(MAX_ATTEMPTS) else target.coerceAtMost(MAX_ATTEMPTS)
    val driftLimitPx: Float = optics.shortSidePx * DRIFT_LIMIT

    /** Longest wait after the press. About 5 s for 12 strict frames of 1/8 s. */
    fun deadlineMs(exposureNs: Long): Long = 1000 + attempts * (maxOf(34L, exposureNs / 1_000_000, spacingMs) + 40)

    private class Judged(val frame: CollectedFrame, val blur: Float, val drift: Float, val matches: Boolean)

    private fun judge(frames: List<CollectedFrame>, motion: MotionPath, clockOffsetNs: Long, pressed: Pointing?): List<Judged> {
        val first = frames.firstOrNull() ?: return emptyList()
        return frames.map { f ->
            val start = f.timestampNs + clockOffsetNs
            // No gyroscope, or none for this moment: the frame counts as good and the merge weighs it.
            val blur = motion.excursion(start, start + f.exposureNs, optics.focalPx) ?: 0f
            val centre = motion.at(start + f.exposureNs / 2, optics.focalPx)
            val drift = if (centre == null || pressed == null) 0f else (centre - pressed).length
            val light = f.exposureNs.toDouble() * f.iso
            val expected = first.exposureNs.toDouble() * first.iso
            Judged(f, blur, drift, abs(light - expected) <= expected * 0.05)
        }
    }

    /** The frames that pass, oldest first. Without strict selection only an exposure change fails one. */
    fun good(frames: List<CollectedFrame>, motion: MotionPath, clockOffsetNs: Long, pressed: Pointing?): List<CollectedFrame> {
        val judged = judge(frames, motion, clockOffsetNs, pressed).filter { it.matches }
        if (!strict) return judged.map { it.frame }
        if (judged.isEmpty()) return emptyList()
        val limit = max(BLUR_FLOOR_PX, judged.map { it.blur }.sorted()[(judged.size - 1) / 2] * BLUR_RATIO)
        return judged.filter { it.blur <= limit && (driftLimitPx <= 0f || it.drift <= driftLimitPx) }.map { it.frame }
    }

    /** The frames to merge: the good ones up to the target, topped up to [MIN_FRAMES] with the least blurred others. */
    fun choose(frames: List<CollectedFrame>, motion: MotionPath, clockOffsetNs: Long, pressed: Pointing?): List<Long> {
        val judged = judge(frames, motion, clockOffsetNs, pressed)
        val good = good(frames, motion, clockOffsetNs, pressed).toSet()
        val chosen = judged.filter { it.frame in good }.sortedBy { it.blur }.take(target)
        val rest = judged.filter { it.matches && it.frame !in good }.sortedBy { it.blur + it.drift }
            .take(max(0, minOf(MIN_FRAMES, target) - chosen.size))
        return (chosen + rest).map { it.frame.timestampNs }.sorted()
    }
}

/** A running collection, for the viewfinder. [offset] is in units of the drift limit; null without the alignment aid. */
data class MfsrProgress(val good: Int, val target: Int, val offset: Pointing?)

/** All [frames] of a press are in memory since [atNs]: the phone may move. */
data class MfsrTaken(val frames: Int, val atNs: Long)

/** MFSR's frames for one press. Runs on the capture worker; [progress] feeds the viewfinder. */
class MfsrCollector(
    private val preview: RawPreviewCoordinator,
    private val motion: HandMotion,
    private val elapsedNs: () -> Long = android.os.SystemClock::elapsedRealtimeNanos,
    private val monotonicNs: () -> Long = System::nanoTime
) {
    /** The frame count for the scene. */
    fun frameCount(mfsr: MfsrSettings): Int {
        val optics = preview.mfsrOptics(mfsr.scale.scaleX2) ?: return MfsrSettings.DEFAULT_FRAMES
        val movement = motion.read { movement(elapsedNs(), FRAME_NS, 12, optics.focalPx) }
        return mfsrAutoFrames(mfsr.scale, MfsrScene(optics.noiseSigma, movement, optics.memoryFrames), mfsr.motion)
    }

    /** Freezes the frames for this press and returns how many; under 2 there is nothing to merge. */
    fun prepare(mfsr: MfsrSettings): Int {
        mutableTaken.value = null
        return gather(mfsr).also { if (it >= 2) mutableTaken.value = MfsrTaken(it, elapsedNs()) }
    }

    private fun gather(mfsr: MfsrSettings): Int {
        val frames = frameCount(mfsr)
        // The frames from before the press are worthless when the phone was still moving: take new ones.
        val restless = !mfsr.collectsAfterPress && preview.mfsrOptics(mfsr.scale.scaleX2)?.let { optics ->
            motion.read { settledJustNow(elapsedNs(), FRAME_NS, frames, optics.focalPx) }
        } == true
        if (!mfsr.collectsAfterPress && !restless)
            return preview.prepareExperimentalMultiframe(frames, bracket = false, quadMerge = false)
        val pressedNs = preview.beginMultiframeCollection(mfsr.motion.spacingMs * 1_000_000)
        // A flash or long exposure takes its own frames after the press.
        if (pressedNs == 0L) return preview.prepareExperimentalMultiframe(frames, bracket = false, quadMerge = false)
        try {
            return collect(frames, if (restless) mfsr.copy(strict = true) else mfsr, pressedNs)
        } finally {
            mutableProgress.value = null
        }
    }

    private fun collect(target: Int, mfsr: MfsrSettings, pressedNs: Long): Int {
        val optics = preview.mfsrOptics(mfsr.scale.scaleX2) ?: MfsrOptics(0f, 0f, 0f, target)
        val picker = MfsrFramePicker(target, mfsr.strict, optics, mfsr.motion.spacingMs)
        // Camera timestamps run on the gyroscope's clock (since boot) or on the one that stops in deep sleep.
        val now = elapsedNs()
        val monotonic = monotonicNs()
        val clockOffset = if (abs(now - pressedNs) <= abs(monotonic - pressedNs)) 0L else now - monotonic
        val origin = motion.read { at(now, optics.focalPx) }
        var frames = emptyList<CollectedFrame>()
        while (true) {
            frames = preview.collectedMultiframeFrames(pressedNs)
            val good = motion.read { picker.good(frames, this, clockOffset, origin) }
            val offset = if (!mfsr.guide || origin == null || picker.driftLimitPx <= 0f) null
                else motion.read { at(elapsedNs(), optics.focalPx) }?.let { it - origin }
                    ?.let { Pointing(it.x / picker.driftLimitPx, it.y / picker.driftLimitPx) }
            mutableProgress.value = MfsrProgress(minOf(good.size, target), target, offset)
            val waitedMs = (elapsedNs() - now) / 1_000_000
            if (good.size >= target || frames.size >= picker.attempts ||
                waitedMs >= picker.deadlineMs(frames.firstOrNull()?.exposureNs ?: 0L)) break
            Thread.sleep(POLL_MS)
        }
        val chosen = motion.read { picker.choose(frames, this, clockOffset, origin) }
        android.util.Log.i("RawrMfsr", "MFSR_COLLECT target=$target seen=${frames.size} chosen=${chosen.size} strict=${mfsr.strict} motion=${mfsr.motion} " +
            "waitMs=${(elapsedNs() - now) / 1_000_000}")
        return preview.prepareCollectedMultiframe(chosen)
    }

    companion object {
        private const val POLL_MS = 30L
        private const val FRAME_NS = 33_000_000L
        private val mutableProgress = MutableStateFlow<MfsrProgress?>(null)
        /** The collection running now, if any. */
        val progress: StateFlow<MfsrProgress?> = mutableProgress
        private val mutableTaken = MutableStateFlow<MfsrTaken?>(null)
        /** The last press whose frames are all in; null from the next press until its own are. */
        val taken: StateFlow<MfsrTaken?> = mutableTaken
    }
}

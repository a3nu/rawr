package com.rawr.camera.model

/** A control preference, not a restriction on the camera's exposure values. */
enum class ManualExposureStep(val label: String) {
    Default("Default"), Third("1/3 stop"), Half("1/2 stop"), Full("1 stop")
}

/** All values stay available to the backend and MEM; only the gesture's next detent is filtered. */
data class ManualExposureChoices(
    val defaultIds: Set<String>,
    val thirdIds: Set<String>,
    val halfIds: Set<String>,
    val fullIds: Set<String>,
    val standardLabels: Map<String, String> = emptyMap()
) {
    fun ids(step: ManualExposureStep): Set<String> = when (step) {
        ManualExposureStep.Default -> defaultIds
        ManualExposureStep.Third -> thirdIds
        ManualExposureStep.Half -> halfIds
        ManualExposureStep.Full -> fullIds
    }
}

/** Video angles and EV have no manual-step grid and keep their original behaviour. */
fun DiscreteExposureCapability.usesStandardSteps(step: ManualExposureStep): Boolean =
    manualChoices != null && step != ManualExposureStep.Default

fun DiscreteExposureCapability.usesMagneticSteps(step: ManualExposureStep): Boolean =
    !usesStandardSteps(step) && magneticSnapAnchorIds.isNotEmpty()

/**
 * Skip to the next selectable candidate strictly in the gesture direction.
 * An off-grid value (including a recalled MEM value) is never modified
 * until the user moves a control. The bounds are always accessible.
 */
fun DiscreteExposureCapability.adjustmentIndex(
    from: Int,
    direction: Int,
    step: ManualExposureStep,
    tap: Boolean = false
): Int {
    if (direction == 0) return from
    val sign = if (direction < 0) -1 else 1
    val choices = if (tap && usesMagneticSteps(step)) magneticSnapAnchorIds
        else manualChoices?.ids(step)
    var next = (from + sign).coerceIn(0, candidates.lastIndex)
    if (choices == null) return next
    while (next in 1 until candidates.lastIndex && candidates[next].id !in choices) next += sign
    return next
}

/**
 * The first standard detent from an exact Auto readout should not skip a nearby value due to
 * the readout's nearest grid projection. Start just below/above the actual value, in the
 * direction of travel. ISO and shutter ids use their numeric quantities in this grid only.
 */
internal fun DiscreteExposureCapability.directionalSeedIndex(
    appliedValue: Long?, direction: Int, fallbackIndex: Int, step: ManualExposureStep
): Int {
    if (appliedValue == null || direction == 0 || !usesStandardSteps(step)) return fallbackIndex
    fun value(index: Int) = candidates[index].id.substringAfter(':', "").toLongOrNull()
    return if (direction > 0) {
        candidates.indices.lastOrNull { value(it)?.let { v -> v <= appliedValue } == true } ?: 0
    } else {
        candidates.indices.firstOrNull { value(it)?.let { v -> v >= appliedValue } == true } ?: candidates.lastIndex
    }
}

fun DiscreteExposureCapability.adjustmentLabel(id: String, step: ManualExposureStep): String =
    if (usesStandardSteps(step)) manualChoices?.standardLabels?.get(id) ?: candidate(id)?.displayLabel.orEmpty()
    else candidate(id)?.displayLabel.orEmpty()

fun DiscreteExposureCapability.adjustmentLabelsAround(id: String, step: ManualExposureStep): ExposureLabels {
    if (!usesStandardSteps(step)) return labelsAround(id)
    val index = indexOf(id)
    require(index >= 0)
    val previous = adjustmentIndex(index, -1, step)
    val next = adjustmentIndex(index, 1, step)
    return ExposureLabels(
        if (previous != index) adjustmentLabel(candidates[previous].id, step) else "",
        adjustmentLabel(id, step),
        if (next != index) adjustmentLabel(candidates[next].id, step) else ""
    )
}

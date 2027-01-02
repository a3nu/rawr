package com.rawr.camera.integration

import com.rawr.camera.settings.model.MfsrSettings
import com.rawr.camera.settings.model.MultiframeTuning

/**
 * The multiframe settings as the engine reads them (native: capture/multiframe/MultiframeWire.h, which lists the
 * indices). The engine refuses a length it does not know, so a value appended here needs its counterpart there;
 * tests/fixtures/multiframe_wire.txt checks both sides.
 */
internal fun multiframeWireValues(
    tuning: MultiframeTuning,
    mfsr: MfsrSettings,
    chromaDenoise: Boolean,
    detailRestore: Boolean,
    rextureFullStep: Boolean,
    cpuAlign: Int,
    narrowSearch: Boolean,
    halfPyramid: Boolean,
    fitMotionCheck: Boolean
): FloatArray {
    fun flag(on: Boolean) = if (on) 1f else 0f
    return tuning.nativeValues() + flag(chromaDenoise) + tuning.nativeMergeValues() +
        floatArrayOf(
            if (!detailRestore) 0f else if (rextureFullStep) 2f else 1f,
            cpuAlign.coerceIn(0, 2).toFloat(),
            flag(narrowSearch), flag(halfPyramid), flag(fitMotionCheck),
            tuning.nativeMfsrValue(), mfsr.scale.scaleX2.toFloat(), flag(mfsr.strict),
            mfsr.motion.wire.toFloat()
        )
}

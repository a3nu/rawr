package com.rawr.camera.settings.model

/** Presentation preference only; not part of the capture recipe. */
enum class CompositionViewfinderMode { OVF, EVF;
    fun toggled() = if (this == OVF) EVF else OVF
}

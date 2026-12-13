#pragma once

namespace rawrcam::encoding {
// Preset factors in hundredths. Keep in sync with COMPOSITION_FACTOR_RANGE in CompositionCrop.kt.
// 100 remains the uncropped sentinel, not a selectable crop preset.
inline constexpr bool isCompositionFactor(int factor100) noexcept {
    return factor100 >= 105 && factor100 <= 200;
}
inline constexpr int compositionFactorOrNative(int factor100) noexcept {
    return isCompositionFactor(factor100) ? factor100 : 100;
}
}  // namespace rawrcam::encoding

#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <thread>
#include <vector>

#include "imaging/QuadGainField.h"
#include "imaging/QuadHotPixel.h"
#include "metadata/FrameMetadataSnapshot.h"

namespace rawrcam::capture::multiframe {

// What a quad sensor's own samples need before they are merged or remosaiced: the four photosites under one colour
// filter evened out (QuadGainField, fitted once per burst) and defects repaired. A defect would be resampled into its
// neighbours, and the Bayer repairs take a quad neighbour for another colour.
class QuadSamples {
   public:
    void correct(std::vector<std::uint8_t>& raw16, std::uint32_t width, std::uint32_t height,
                 const metadata::FrameMetadataSnapshot& metadata) {
        const auto& levels = metadata.blackLevelPhysicalRggb;
        const float black = 0.25f * (levels[0] + levels[1] + levels[2] + levels[3]);
        const std::uint32_t threads = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
        auto* raw = reinterpret_cast<std::uint16_t*>(raw16.data());
        if (!field_) field_ = imaging::fitQuadGainField(raw, width, height, black, metadata.effectiveWhiteLevel, threads);
        if (field_->active) imaging::applyQuadGainField(raw, width, height, black, *field_, threads);
        auto defects = imaging::findQuadHotPixels(raw, width, height, black, field_->noiseSlope, field_->noiseFloor, 1.0f,
                                                  threads);
        const auto& listed = metadata.hotPixelMap;  // x, y pairs
        for (std::size_t i = 0; i + 1 < listed.size(); i += 2)
            if (listed[i] >= 0 && listed[i + 1] >= 0 && std::uint32_t(listed[i]) < width &&
                std::uint32_t(listed[i + 1]) < height)
                defects.push_back(std::uint32_t(listed[i + 1]) * width + std::uint32_t(listed[i]));
        std::sort(defects.begin(), defects.end());
        imaging::repairQuadPixels(raw, width, defects);
    }

   private:
    std::optional<imaging::QuadGainField> field_;
};

}  // namespace rawrcam::capture::multiframe

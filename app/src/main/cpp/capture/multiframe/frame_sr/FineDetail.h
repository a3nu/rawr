#pragma once
#include <cstddef>
#include <cstdint>

namespace rawrcam::frame_sr {
// How much a RAW16 frame's nearest green samples differ, to compare frames of one burst with the same exposure: motion
// blur lowers it first. Mean squared difference in codes, noise included. cfa: 0 RGGB, 1 GRBG, 2 GBRG, 3 BGGR.
inline double fineDetail(const std::uint16_t* raw, std::uint32_t width, std::uint32_t height, std::uint32_t cfa,
                         bool quad) noexcept {
    const std::uint32_t period = quad ? 4 : 2, fine = quad ? 1 : 2, green = (cfa == 0 || cfa == 3) ? period / 2 : 0;
    const std::uint32_t step = ((width > height ? width : height) / 1024 + 1) * 4;  // whole periods
    double sum = 0;
    std::uint64_t count = 0;
    for (std::uint32_t y = 8; y + 8 < height; y += step)
        for (std::uint32_t x = 8 + green; x + 8 < width; x += step) {
            const std::uint16_t* p = raw + std::size_t(y) * width + x;
            const double h = double(p[fine]) - p[0], v = double(p[std::size_t(fine) * width]) - p[0];
            sum += h * h + v * v;
            ++count;
        }
    return count ? sum / double(count) : 0;
}
}  // namespace rawrcam::frame_sr

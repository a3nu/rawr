#pragma once
#include <cstdint>
#include <cstdlib>

namespace rawrcam::frame_sr {
// Which mosaic the samples of a frame really have, read from the frame itself.
enum class Mosaic { Unclear, Bayer, Quad };

// Neighbours differ most where the colour filter changes: at every photosite on a Bayer sensor (and on one whose camera
// already turned its quad pixels into Bayer), at every second one on a quad sensor. A dark or colourless frame, where
// the filters make no difference, is unclear.
inline Mosaic mosaicOf(const std::uint8_t* raw16, std::uint32_t width, std::uint32_t height,
                       std::uint32_t rowStrideBytes) noexcept {
    std::uint64_t inside[2]{}, across[2]{}, same[2]{};
    const auto at = [&](std::uint32_t x, std::uint32_t y) {
        const std::uint8_t* p = raw16 + std::size_t(y) * rowStrideBytes + 2 * std::size_t(x);
        return int(p[0] | p[1] << 8);
    };
    const auto step = [](std::uint32_t n) { return (n / 256 + 1) * 4; };
    for (std::uint32_t y = 8; y + 8 < height; y += step(height))
        for (std::uint32_t x = 8; x + 8 < width; x += step(width))
            for (std::uint32_t k = 0; k < 4; ++k) {  // one period of a quad sensor along both axes
                const int h = at(x + k, y), v = at(x, y + k);
                (k & 1 ? across : inside)[0] += std::uint64_t(std::abs(h - at(x + k + 1, y)));
                (k & 1 ? across : inside)[1] += std::uint64_t(std::abs(v - at(x, y + k + 1)));
                same[0] += std::uint64_t(std::abs(h - at(x + k + 2, y)));
                same[1] += std::uint64_t(std::abs(v - at(x, y + k + 2)));
            }
    const auto more = [](std::uint64_t a, std::uint64_t b) { return a * 10 > b * 13; };
    if (more(across[0], inside[0]) && more(across[1], inside[1])) return Mosaic::Quad;
    if (more(inside[0] + across[0], same[0]) && more(inside[1] + across[1], same[1]) && !more(across[0], inside[0]) &&
        !more(across[1], inside[1]))
        return Mosaic::Bayer;
    return Mosaic::Unclear;
}
}  // namespace rawrcam::frame_sr

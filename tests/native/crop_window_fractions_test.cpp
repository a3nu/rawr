// The presentation window of a crop (video framing, padded raw edges) in the rotated frame the shader samples.
#include <cassert>
#include <cmath>
#include <vector>

#include "encoding/jpeg/CompositionJpegCrop.h"

#include "geometry/DisplayToSensorMapper.h"

using rawrcam::geometry::SourceCropRect;
using rawrcam::geometry::cropWindowFractions;

static bool near(float a, float b) { return std::fabs(a - b) < 1e-5f; }

// What the window was before it could be off-centre: centred in the rotated frame, axes swapped on odd turns.
static void centredWindow(uint32_t sw, uint32_t sh, const SourceCropRect& crop, uint32_t turns, float& x0, float& y0,
                          float& x1, float& y1) {
    const bool swapped = turns & 1u;
    const float rotatedW = swapped ? float(sh) : float(sw), rotatedH = swapped ? float(sw) : float(sh);
    const float cropW = swapped ? float(crop.h) : float(crop.w), cropH = swapped ? float(crop.w) : float(crop.h);
    const float fx = cropW / rotatedW, fy = cropH / rotatedH;
    x0 = (1.0f - fx) * 0.5f;
    y0 = (1.0f - fy) * 0.5f;
    x1 = 1.0f - x0;
    y1 = 1.0f - y0;
}

int main() {
    // Every centred window (the video 4K / 1080p crops of the live preview) is unchanged, at every turn.
    const uint32_t sizes[][2] = {{4096, 3072}, {4080, 3064}, {2048, 1536}, {8192, 6144}};
    const uint32_t crops[][2] = {{3840, 2160}, {1920, 1080}, {3072, 2304}, {1280, 720}, {2048, 1536}};
    for (const auto& s : sizes)
        for (const auto& c : crops) {
            if (c[0] > s[0] || c[1] > s[1]) continue;
            const SourceCropRect crop{(s[0] - c[0]) / 2, (s[1] - c[1]) / 2, c[0], c[1], true};
            for (uint32_t turns = 0; turns < 4; ++turns) {
                float a[4], b[4];
                cropWindowFractions(s[0], s[1], crop, turns, a[0], a[1], a[2], a[3]);
                centredWindow(s[0], s[1], crop, turns, b[0], b[1], b[2], b[3]);
                for (int i = 0; i < 4; ++i) assert(near(a[i], b[i]));
            }
        }

    // A window that is not centred (padded bottom rows dropped: the top 2560 of 3072 rows) lands on the right edge
    // of the rotated frame for each turn.
    const SourceCropRect keepTop{0, 0, 4096, 2560, true};
    const float kept = 2560.0f / 3072.0f;
    float x0, y0, x1, y1;
    cropWindowFractions(4096, 3072, keepTop, 0, x0, y0, x1, y1);
    assert(near(x0, 0) && near(x1, 1) && near(y0, 0) && near(y1, kept));
    cropWindowFractions(4096, 3072, keepTop, 1, x0, y0, x1, y1);  // sourceUv = (q.y, 1 - q.x)
    assert(near(x0, 1 - kept) && near(x1, 1) && near(y0, 0) && near(y1, 1));
    cropWindowFractions(4096, 3072, keepTop, 2, x0, y0, x1, y1);  // (1 - q.x, 1 - q.y)
    assert(near(x0, 0) && near(x1, 1) && near(y0, 1 - kept) && near(y1, 1));
    cropWindowFractions(4096, 3072, keepTop, 3, x0, y0, x1, y1);  // (1 - q.y, q.x)
    assert(near(x0, 0) && near(x1, kept) && near(y0, 0) && near(y1, 1));

    // Disabled, empty or out-of-range windows leave the whole frame.
    for (const SourceCropRect& bad : {SourceCropRect{0, 0, 4096, 2560, false}, SourceCropRect{0, 0, 0, 100, true},
                                      SourceCropRect{0, 600, 4096, 2560, true}, SourceCropRect{10, 0, 4096, 100, true}}) {
        cropWindowFractions(4096, 3072, bad, 1, x0, y0, x1, y1);
        assert(near(x0, 0) && near(y0, 0) && near(x1, 1) && near(y1, 1));
    }
    // Composition JPEGs use the same centered crop as the DNG metadata, but round to whole pixels.
    using namespace rawrcam::encoding::jpeg;
    for (int f = -1; f <= 201; ++f) {
        const bool valid = f >= 105 && f <= 200;
        assert(rawrcam::encoding::isCompositionFactor(f) == valid);
        assert(rawrcam::encoding::compositionFactorOrNative(f) == (valid ? f : 100));
    }
    const uint32_t photoSizes[][2] = {{8176, 6128}, {4096, 3072}, {16384, 12288}, {6128, 8176}, {801, 603}, {1, 1}};
    for (const auto& s : photoSizes) {
        for (int f = 100; f <= 200; ++f) {
            if (f > 100 && f < 105) continue;
            const auto crop = compositionJpegRect(s[0], s[1], f);
            assert(crop.width > 0 && crop.height > 0);
            assert(crop.left + crop.width <= s[0] && crop.top + crop.height <= s[1]);
            assert(std::abs(double(crop.width) - double(s[0]) * 100.0 / f) <= .5 + 1e-9);
            assert(std::abs(double(crop.height) - double(s[1]) * 100.0 / f) <= .5 + 1e-9);
            assert(s[0] - crop.left - crop.width - crop.left <= 1);
            assert(s[1] - crop.top - crop.height - crop.top <= 1);
            const auto fullMap = compositionMapRect(crop, s[0], s[1], s[0], s[1]);
            assert(fullMap.left == crop.left && fullMap.top == crop.top && fullMap.width == crop.width && fullMap.height == crop.height);
            const auto mw = std::max(1u, s[0] / 2), mh = std::max(1u, s[1] / 2);
            const auto halfMap = compositionMapRect(crop, s[0], s[1], mw, mh);
            assert(halfMap.width > 0 && halfMap.height > 0);
            assert(halfMap.left + halfMap.width <= mw && halfMap.top + halfMap.height <= mh);
            assert(std::abs(double(halfMap.left) - double(crop.left) * mw / s[0]) <= 1.0);
            assert(std::abs(double(halfMap.top) - double(crop.top) * mh / s[1]) <= 1.0);
            assert(std::abs(double(halfMap.left + halfMap.width) - double(crop.left + crop.width) * mw / s[0]) <= 1.0);
            assert(std::abs(double(halfMap.top + halfMap.height) - double(crop.top + crop.height) * mh / s[1]) <= 1.0);
        }
    }
    // Non-packed rows must start at the correct source pixel, without mutating the input.
    constexpr uint32_t w = 103, h = 77;
    std::vector<unsigned char> pixels(w * h * 4);
    for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = static_cast<unsigned char>(i % 251);
    const auto original = pixels;
    for (int f = 105; f <= 200; ++f) {
        const auto crop = compositionJpegRect(w, h, f);
        const auto* start = compositionPixels(pixels.data(), w, crop);
        for (uint32_t y = 0; y < crop.height; ++y)
            for (uint32_t x = 0; x < crop.width * 4; ++x)
                assert(start[size_t(y) * w * 4 + x] == original[(size_t(y + crop.top) * w + crop.left) * 4 + x]);
    }
    assert(original == pixels);
    for (int invalid : {0, 100, 104, 201}) {
        const auto full = compositionJpegRect(w, h, invalid);
        assert(full.left == 0 && full.top == 0 && full.width == w && full.height == h);
    }
    return 0;
}

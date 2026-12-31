// The adapter's frame loader, image area and code scale against its plain path.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "capture/multiframe/frame_sr/FrameSr.h"

using rawrcam::imaging::RawSnapshot;
namespace frame_sr = rawrcam::frame_sr;

namespace {
constexpr unsigned kWidth = 4096, kHeight = 2048, kFrames = 6, kBorderLeft = 16, kBorderTop = 8;

std::uint16_t read(const std::vector<std::uint8_t>& pixels, std::size_t i) {
    return std::uint16_t(pixels[2 * i] | pixels[2 * i + 1] << 8);
}

RawSnapshot frame(unsigned index, unsigned borderLeft, unsigned borderTop) {
    RawSnapshot out;
    out.width = kWidth + borderLeft;
    out.height = kHeight + borderTop;
    out.packedRowStrideBytes = out.width * 2;
    out.raw16.assign(std::size_t(out.packedRowStrideBytes) * out.height, 0xff);
    auto& m = out.metadata;
    m.exposureTimeNs = 10'000'000;
    m.sensitivity = 100;
    m.blackLevelPhysicalRggb = {64, 64, 64, 64};
    m.effectiveWhiteLevel = 1023;
    m.sensorNoiseProfile = {1e-4, 1e-6, 1e-4, 1e-6, 1e-4, 1e-6, 1e-4, 1e-6};
    const float shiftX = 0.35f * index, shiftY = 0.6f * index;
    std::mt19937 random(index);
    std::uniform_real_distribution<float> noise(-3.0f, 3.0f);
    for (unsigned y = 0; y < kHeight; ++y)
        for (unsigned x = 0; x < kWidth; ++x) {
            const float u = x + shiftX, v = y + shiftY;
            const float scene = 400.0f + 130.0f * std::sin(u * 0.11f) * std::cos(v * 0.13f) +
                                90.0f * std::sin((u + v) * 0.031f) + 60.0f * std::cos(u * 0.47f - v * 0.23f);
            const auto code = std::uint16_t(std::lround(scene + noise(random)));
            auto* p = out.raw16.data() + (std::size_t(y + borderTop) * out.width + x + borderLeft) * 2;
            p[0] = std::uint8_t(code);
            p[1] = std::uint8_t(code >> 8);
        }
    return out;
}
}  // namespace

int main() {
    std::vector<RawSnapshot> plain, padded;
    for (unsigned i = 0; i < kFrames; ++i) {
        plain.push_back(frame(i, 0, 0));
        padded.push_back(frame(i, kBorderLeft, kBorderTop));
    }
    frame_sr::Request request;
    for (const auto& f : plain) request.frames.push_back(&f);
    request.cfa = 3;
    request.scaleX2 = 3;
    request.equivalentMm = 24;
    request.ordinaryBayer = true;
    frame_sr::Result base;
    assert(frame_sr::merge(request, base) == frame_sr::Status::Ok);
    assert(base.cropWidth == 2728 && base.cropHeight == 1364 && base.width == 4092 && base.height == 2046);
    assert(base.pixels.size() == std::size_t(base.width) * base.height * 2);

    // Loaded one at a time from a buffer with a border, centred in the image area, codes times 16.
    RawSnapshot resident;
    auto loaded = request;
    loaded.frames.clear();
    loaded.loadCount = kFrames;
    loaded.load = [&](std::size_t i) -> const RawSnapshot* {
        resident = padded[i];
        return &resident;
    };
    loaded.areaLeft = kBorderLeft;
    loaded.areaTop = kBorderTop;
    loaded.areaWidth = kWidth;
    loaded.areaHeight = kHeight;
    loaded.codeScale = 16;
    frame_sr::Result scaled;
    assert(frame_sr::merge(loaded, scaled) == frame_sr::Status::Ok);
    assert(scaled.width == base.width && scaled.height == base.height && scaled.reference == base.reference);
    assert(scaled.left == base.left + kBorderLeft && scaled.top == base.top + kBorderTop);
    for (std::size_t i = 0; i < std::size_t(base.width) * base.height; ++i)
        assert(std::abs(int(read(scaled.pixels, i)) - 16 * int(read(base.pixels, i))) <= 8);

    // A failed read publishes nothing.
    loaded.load = [](std::size_t) -> const RawSnapshot* { return nullptr; };
    frame_sr::Result failed;
    assert(frame_sr::merge(loaded, failed) == frame_sr::Status::Failed && failed.pixels.empty());
    std::puts("PASS frame_sr adapter");
}

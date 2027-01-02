// The adapter's frame loader, image area and code scale against its plain path.
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "capture/multiframe/frame_sr/FineDetail.h"
#include "capture/multiframe/frame_sr/FrameSr.h"
#include "capture/multiframe/frame_sr/MosaicLayout.h"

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
    // The sharper of two frames is found in every mosaic.
    for (const bool quad : {false, true})
        for (unsigned cfa = 0; cfa < 4; ++cfa) {
            std::vector<std::uint16_t> sharp(256 * 256), blurred(256 * 256);
            const auto detail = [](int x, int y) { return 400 + 200 * std::sin(x * 1.1) * std::cos(y * 0.9); };
            for (int y = 0; y < 256; ++y)
                for (int x = 0; x < 256; ++x) {
                    sharp[y * 256 + x] = std::uint16_t(detail(x, y));
                    blurred[y * 256 + x] = std::uint16_t((detail(x - 1, y) + detail(x, y) + detail(x + 1, y)) / 3);
                }
            assert(frame_sr::fineDetail(sharp.data(), 256, 256, cfa, quad) >
                   1.05 * frame_sr::fineDetail(blurred.data(), 256, 256, cfa, quad));
        }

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
    request.knownMosaic = true;
    request.areaLeft = 1024;
    request.areaTop = 512;
    request.areaWidth = request.areaHeight = 1024;
    frame_sr::Result base;
    assert(frame_sr::merge(request, base) == frame_sr::Status::Ok);
    // The whole area, larger: never a crop of it.
    assert(base.cropWidth == 1024 && base.cropHeight == 1024 && base.width == 1536 && base.height == 1536);
    assert(base.left == 1024 && base.top == 512);
    assert(base.pixels.size() == std::size_t(base.width) * base.height * 2);

    // Without an area it is the whole frame.
    auto single = request;
    single.frames.resize(1);
    single.scaleX2 = 2;
    single.areaLeft = single.areaTop = single.areaWidth = single.areaHeight = 0;
    frame_sr::Result full;
    assert(frame_sr::merge(single, full) == frame_sr::Status::Ok);
    assert(full.width == kWidth && full.height == kHeight && full.left == 0 && full.cropWidth == kWidth);

    // Loaded one at a time from a buffer with a border, codes times 16.
    RawSnapshot resident;
    auto loaded = request;
    loaded.frames.clear();
    loaded.loadCount = kFrames;
    loaded.load = [&](std::size_t i) -> const RawSnapshot* {
        resident = padded[i];
        return &resident;
    };
    loaded.areaLeft += kBorderLeft;
    loaded.areaTop += kBorderTop;
    loaded.codeScale = 16;
    frame_sr::Result scaled;
    assert(frame_sr::merge(loaded, scaled) == frame_sr::Status::Ok);
    assert(scaled.width == base.width && scaled.height == base.height && scaled.reference == base.reference);
    assert(scaled.left == base.left + kBorderLeft && scaled.top == base.top + kBorderTop);
    for (std::size_t i = 0; i < std::size_t(base.width) * base.height; ++i)
        assert(std::abs(int(read(scaled.pixels, i)) - 16 * int(read(base.pixels, i))) <= 8);

    // Three colours per pixel: the CFA output is the same reconstruction, one colour per site.
    auto colour = loaded;
    colour.areaWidth = colour.areaHeight = 512;
    frame_sr::Result mosaic;
    assert(frame_sr::merge(colour, mosaic) == frame_sr::Status::Ok);
    colour.linearRgb = true;
    frame_sr::Result rgb;
    assert(frame_sr::merge(colour, rgb) == frame_sr::Status::Ok);
    assert(rgb.support == frame_sr::Support::Full && rgb.usable == kFrames && rgb.cpu);
    assert(rgb.pixels.size() == mosaic.pixels.size() * 3);
    constexpr unsigned kBggr[4] = {2, 1, 1, 0};
    for (std::size_t y = 0; y < mosaic.height; ++y)
        for (std::size_t x = 0; x < mosaic.width; ++x) {
            const std::size_t i = y * mosaic.width + x;
            assert(read(rgb.pixels, 3 * i + kBggr[2 * (y & 1) + (x & 1)]) == read(mosaic.pixels, i));
        }

    // Fewer frames, an unreadable one, or one only: the same size, at a lower level of support.
    const auto level = [&](unsigned count, unsigned unreadable, frame_sr::Support support, unsigned usable) {
        auto few = request;
        few.frames.clear();
        few.scaleX2 = 4;
        few.areaLeft = 1280;
        few.areaTop = 768;
        few.areaWidth = few.areaHeight = 512;
        few.linearRgb = true;
        few.loadCount = count;
        few.preferred = count - 1;
        few.load = [&](std::size_t i) -> const RawSnapshot* { return i < unreadable ? nullptr : &plain[i]; };
        frame_sr::Result out;
        assert(frame_sr::merge(few, out) == frame_sr::Status::Ok);
        assert(out.width == 1024 && out.height == 1024 && out.cropWidth == 512);
        assert(out.support == support && out.usable == usable && out.reference == count - 1);
        // The scene, not a flat or shifted image: compare with the analytic centre of the frame.
        double error = 0, spread = 0;
        const float shiftX = 0.35f * (count - 1), shiftY = 0.6f * (count - 1);
        for (unsigned y = 32; y < 992; y += 3)
            for (unsigned x = 32; x < 992; x += 3) {
                const float u = out.left + (x + 0.5f) / 2 - 0.5f + shiftX, v = out.top + (y + 0.5f) / 2 - 0.5f + shiftY;
                const float scene = 400.0f + 130.0f * std::sin(u * 0.11f) * std::cos(v * 0.13f) +
                                    90.0f * std::sin((u + v) * 0.031f) + 60.0f * std::cos(u * 0.47f - v * 0.23f);
                const double d = read(out.pixels, 3 * (std::size_t(y) * out.width + x) + 1) - scene;
                error += d * d;
                spread += (scene - 400.0) * (scene - 400.0);
            }
        assert(error < 0.002 * spread);
    };
    level(6, 0, frame_sr::Support::Limited, 6);
    {
        // The CPU takes eight frames at 2x.
        auto many = request;
        many.frames.clear();
        many.scaleX2 = 4;
        many.areaWidth = many.areaHeight = 512;
        many.loadCount = 10;
        many.load = [&](std::size_t i) { return &plain[i % kFrames]; };
        frame_sr::Result out;
        assert(frame_sr::merge(many, out) == frame_sr::Status::Ok && out.usable == 8 && out.cpu);
    }
    level(4, 1, frame_sr::Support::Few, 3);
    level(2, 0, frame_sr::Support::Few, 2);
    level(1, 0, frame_sr::Support::Single, 1);
    level(6, 5, frame_sr::Support::Single, 1);

    // Auto exposure drifted by 4% between the frames: scaled out, the picture keeps the reference's brightness.
    auto drifted = plain;
    for (unsigned i = 1; i < kFrames; ++i) {
        drifted[i].metadata.exposureTimeNs = 10'400'000;
        for (std::size_t p = 0; p < drifted[i].raw16.size(); p += 2) {
            const int code = int(std::lround(64 + (read(drifted[i].raw16, p / 2) - 64) * 1.04));
            drifted[i].raw16[p] = std::uint8_t(code);
            drifted[i].raw16[p + 1] = std::uint8_t(code >> 8);
        }
    }
    auto uneven = request;
    uneven.frames.clear();
    for (const auto& f : drifted) uneven.frames.push_back(&f);
    frame_sr::Result even;
    assert(frame_sr::merge(uneven, even) == frame_sr::Status::Invalid);  // not without its gains
    uneven.gains.assign(kFrames, 1.0f / 1.04f);
    uneven.gains[0] = 1.0f;
    assert(frame_sr::merge(uneven, even) == frame_sr::Status::Ok && even.reference == base.reference);
    double difference = 0;
    const std::size_t sites = std::size_t(base.width) * base.height;
    for (std::size_t i = 0; i < sites; ++i) difference += std::abs(int(read(even.pixels, i)) - int(read(base.pixels, i)));
    assert(difference / double(sites) < 1.0);

    // A grey scene on a sensor whose red and blue are weaker than green stays grey, given the white balance.
    constexpr float kResponse[3] = {0.5f, 1.0f, 0.6f};
    auto tinted = plain;
    for (auto& f : tinted)
        for (unsigned y = 0; y < kHeight; ++y)
            for (unsigned x = 0; x < kWidth; ++x) {
                const std::size_t i = std::size_t(y) * kWidth + x;
                const int code = int(std::lround(64 + (read(f.raw16, i) - 64) * kResponse[kBggr[2 * (y & 1) + (x & 1)]]));
                f.raw16[2 * i] = std::uint8_t(code);
                f.raw16[2 * i + 1] = std::uint8_t(code >> 8);
            }
    const auto tint = [&](std::array<float, 3> balance) {
        auto grey = request;
        grey.frames.clear();
        for (const auto& f : tinted) grey.frames.push_back(&f);
        grey.areaWidth = grey.areaHeight = 256;
        grey.linearRgb = true;
        grey.codeScale = 16;
        grey.balance = balance;
        frame_sr::Result out;
        assert(frame_sr::merge(grey, out) == frame_sr::Status::Ok);
        double error = 0;
        const std::size_t count = std::size_t(out.width) * out.height;
        for (std::size_t i = 0; i < count; ++i) {
            float c[3];
            for (std::size_t k = 0; k < 3; ++k) c[k] = (read(out.pixels, 3 * i + k) / 16.0f - 64) / kResponse[k];
            error += std::abs(c[0] - c[1]) + std::abs(c[2] - c[1]);
        }
        return error / double(count);
    };
    const double balanced = tint({2.0f, 1.0f, 1.0f / 0.6f}), unbalanced = tint({1, 1, 1});
    std::printf("grey tint %.2f codes balanced, %.2f not\n", balanced, unbalanced);
    assert(balanced < 0.5 * unbalanced);

    // The same coloured scene from a quad sensor (every filter over 2x2 photosites), recognised from its samples and
    // rebuilt without a remosaic. Undoing the merge's blur brings it closer to the scene, for either mosaic.
    const auto detail = [](float u, float v) {
        return 400.0f + 110.0f * std::sin(u * 0.11f) * std::cos(v * 0.13f) + 70.0f * std::sin(u * 1.1f + v * 0.5f);
    };
    const auto shoot = [&](bool quad, bool white) {
        auto burst = plain;
        for (unsigned i = 0; i < kFrames; ++i) {
            std::mt19937 random(40 + i);
            std::uniform_real_distribution<float> noise(-3.0f, 3.0f);
            for (unsigned y = 0; y < kHeight; ++y)
                for (unsigned x = 0; x < kWidth; ++x) {
                    const unsigned shift = quad ? 1 : 0;
                    const float response = white ? 1.0f : kResponse[kBggr[2 * (y >> shift & 1) + (x >> shift & 1)]];
                    const int code = int(std::lround(64 + (detail(x + 0.35f * i, y + 0.6f * i) - 64) * response + noise(random)));
                    const std::size_t p = std::size_t(y) * kWidth + x;
                    burst[i].raw16[2 * p] = std::uint8_t(code);
                    burst[i].raw16[2 * p + 1] = std::uint8_t(code >> 8);
                }
        }
        return burst;
    };
    for (const bool quad : {false, true}) {
        const auto burst = shoot(quad, false);
        const auto found = frame_sr::mosaicOf(burst[0].raw16.data(), kWidth, kHeight, kWidth * 2);
        assert(found == (quad ? frame_sr::Mosaic::Quad : frame_sr::Mosaic::Bayer));
        const auto errorWith = [&](bool deblur) {
            auto fine = request;
            fine.frames.clear();
            for (const auto& f : burst) fine.frames.push_back(&f);
            fine.quad = quad;
            fine.deblur = deblur;
            fine.linearRgb = true;
            fine.codeScale = 16;
            fine.scaleX2 = 2;
            fine.areaLeft = 1280;
            fine.areaTop = 768;
            fine.areaWidth = fine.areaHeight = 512;
            fine.balance = {2.0f, 1.0f, 1.0f / 0.6f};
            frame_sr::Result out;
            assert(frame_sr::merge(fine, out) == frame_sr::Status::Ok && out.usable >= 5);
            const auto moved = out.reference;
            double error = 0;
            unsigned n = 0;
            for (unsigned y = 32; y < 480; y += 3)
                for (unsigned x = 32; x < 480; x += 3)
                    for (unsigned c = 0; c < 3; ++c, ++n) {
                        const float u = out.left + x + 0.35f * moved, v = out.top + y + 0.6f * moved;
                        const double d = 64 + (read(out.pixels, 3 * (std::size_t(y) * out.width + x) + c) / 16.0 - 64) / kResponse[c] - detail(u, v);
                        error += d * d;
                    }
            return std::sqrt(error / n);
        };
        const double plainError = errorWith(false), sharp = errorWith(true);
        std::printf("%s error %.1f codes, deblurred %.1f\n", quad ? "quad" : "bayer", plainError, sharp);
        assert(sharp < 0.75 * plainError && sharp < 4.0);
    }
    // Without colour, or too dark to tell, the samples do not decide.
    assert(frame_sr::mosaicOf(shoot(true, true)[0].raw16.data(), kWidth, kHeight, kWidth * 2) == frame_sr::Mosaic::Unclear);
    auto misaligned = request;
    misaligned.quad = true;
    misaligned.areaLeft = 1026;  // not a whole period of a quad mosaic
    assert(frame_sr::merge(misaligned, full) == frame_sr::Status::Invalid);

    // Nothing readable publishes nothing.
    loaded.load = [](std::size_t) -> const RawSnapshot* { return nullptr; };
    frame_sr::Result failed;
    assert(frame_sr::merge(loaded, failed) == frame_sr::Status::Failed && failed.pixels.empty());
    std::puts("PASS frame_sr adapter");
}

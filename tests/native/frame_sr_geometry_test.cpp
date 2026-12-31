#include <cassert>
#include <cmath>
#include <cstdio>

#include "capture/multiframe/frame_sr/FrameSrGeometry.h"

using namespace rawrcam;
using namespace rawrcam::frame_sr;

namespace {
void framing() {
    // The tighter of the scale's crop and the framelines wins; neither is counted twice.
    assert(remainingFactor(100, 150) == 100 && remainingFactor(150, 150) == 100 && remainingFactor(120, 200) == 100);
    assert(remainingFactor(180, 150) == 120 && remainingFactor(140, 100) == 140);
    // 1.55x over 1.5x would leave 1.03x, which no crop expresses.
    assert(remainingFactor(155, 150) == 100);
    // No request or an unknown factor is the whole output.
    assert(remainingFactor(0, 150) == 100);
    const Area crop = centredCrop({8, 4, 4080, 3060}, 3);
    assert(crop.width == 2720 && crop.height == 2040 && crop.left == 8 + 680 && crop.top == 4 + 510);
    const Area whole = centredCrop({0, 0, 4096, 3072}, 2);
    assert(whole.left == 0 && whole.top == 0 && whole.width == 4096 && whole.height == 3072);
}

void area() {
    metadata::SensorGeometry g{};
    g.pixelArrayWidth = 4096;
    g.pixelArrayHeight = 3072;
    g.preCorrectionActiveArray = {7, 4, 4089, 3068, true};
    const auto a = imageArea(g, 4096, 3072);
    assert(a.left == 8 && a.top == 4 && a.width == 4080 && a.height == 3064);
    // Another buffer size is not the pixel array the rectangle describes.
    const auto whole = imageArea(g, 2048, 1536);
    assert(whole.left == 0 && whole.width == 2048);
}

void shading() {
    // A gain that is linear in position stays exact under bilinear resampling.
    constexpr uint32_t columns = 17, rows = 13;
    const Area covered{0, 0, 4000, 3000}, crop{1000, 750, 2000, 1500};
    std::vector<float> map(columns * rows * 4);
    for (uint32_t y = 0; y < rows; ++y)
        for (uint32_t x = 0; x < columns; ++x)
            for (uint32_t c = 0; c < 4; ++c)
                map[(y * columns + x) * 4 + c] = 1.0f + c + float(x) / (columns - 1) + 2.0f * y / (rows - 1);
    const auto out = cropShadingMap(map, columns, rows, covered, crop);
    assert(out.size() == map.size());
    for (uint32_t y = 0; y < rows; ++y)
        for (uint32_t x = 0; x < columns; ++x)
            for (uint32_t c = 0; c < 4; ++c) {
                const float u = 0.25f + 0.5f * x / (columns - 1), v = 0.25f + 0.5f * y / (rows - 1);
                assert(std::fabs(out[(y * columns + x) * 4 + c] - (1.0f + c + u + 2.0f * v)) < 1e-5f);
            }
    assert(cropShadingMap(map, columns, rows, covered, covered) == map);
    assert(cropShadingMap({1.0f}, columns, rows, covered, crop).empty());
}

void context() {
    metadata::CameraContextMetadata camera{};
    camera.geometry.pixelArrayWidth = camera.geometry.rawBufferWidth = 4096;
    camera.geometry.pixelArrayHeight = camera.geometry.rawBufferHeight = 3072;
    camera.geometry.preCorrectionActiveArray = camera.geometry.activeArray = {0, 0, 4096, 3072, true};
    camera.sensorPhysicalSizeMm = {10.0f, 7.5f};
    camera.lensIntrinsicCalibration = {3000.0f, 3000.0f, 2048.0f, 1536.0f, 0.0f};
    camera.lensDistortion = {0.1f, 0.0f, 0.0f, 0.0f, 0.0f};
    geometry::LensDistortionModel model{4096, 3072, 3000.0, 3000.0, 2060.0, 1530.0, {-0.1, 0.02, 0, 0, 0, 0, 0, 0}, 0.97};
    camera.profileDistortion = model;

    const Area crop{1024, 768, 2048, 1536};
    const auto out = croppedContext(camera, 4096, 3072, crop, 4096, 3072);
    assert(out->geometry.pixelArrayWidth == 4096 && out->geometry.activeArray.right == 4096);
    assert(out->sensorPhysicalSizeMm[0] == 5.0f && out->sensorPhysicalSizeMm[1] == 3.75f);
    assert(std::fabs(out->lensIntrinsicCalibration[0] - 6000.0f) < 1e-2f);
    assert(std::fabs(out->lensIntrinsicCalibration[2] - 2048.0f) < 1e-2f);

    // An output pixel reads the same scene point before and after the crop.
    for (const auto& p : {std::array<double, 2>{0, 0}, {4095, 0}, {1000, 2000}, {4095, 3071}}) {
        const auto after = geometry::sourcePixel(*out->profileDistortion, p[0], p[1]);
        const auto before = geometry::sourcePixel(model, (p[0] + 0.5) / 2 + crop.left - 0.5,
                                                  (p[1] + 0.5) / 2 + crop.top - 0.5);
        assert(std::fabs(after[0] - ((before[0] - crop.left + 0.5) * 2 - 0.5)) < 1e-6);
        assert(std::fabs(after[1] - ((before[1] - crop.top + 0.5) * 2 - 0.5)) < 1e-6);
    }
}
}  // namespace

int main() {
    framing();
    area();
    shading();
    context();
    std::puts("PASS frame_sr geometry");
}

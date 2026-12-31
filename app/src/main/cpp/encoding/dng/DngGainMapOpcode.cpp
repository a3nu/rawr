#include "encoding/dng/DngGainMapOpcode.h"

#include <array>
#include <cmath>
#include <cstring>
#include <vector>

#include "geometry/CfaPattern.h"

namespace rawrcam::encoding::dng {
namespace {

// --- GainMap opcode params (big-endian), ported from the retired native
// DNG writer (opcode serializer + Camera2 gain-map adapter). ---
void be32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xffu));
    out.push_back(static_cast<uint8_t>(v & 0xffu));
}
void be64(std::vector<uint8_t>& out, uint64_t v) {
    for (int s = 56; s >= 0; s -= 8) out.push_back(static_cast<uint8_t>((v >> s) & 0xffu));
}
void beFloat(std::vector<uint8_t>& out, float v) {
    uint32_t u;
    std::memcpy(&u, &v, 4);
    be32(out, u);
}
void beDouble(std::vector<uint8_t>& out, double v) {
    uint64_t u;
    std::memcpy(&u, &v, 8);
    be64(out, u);
}

// Experimental OPPO X9U 0.6x factory-calibration fit. Restrict this to the
// rational profile revision (within serialization tolerance); other lenses
// and recalibrations keep the legacy path. The normalized fit is invariant under
// same-aspect scaling (scaledTo preserves the continuous optical centre).
bool matchesOppoUwCalibration(const rawrcam::geometry::LensDistortionModel& m) {
    constexpr std::array<double, 8> k{
        -1.523303199, 0.898303035, -0.000230226, -0.000239175,
        -0.139561295, -1.505052822, 0.867703991, -0.126302408};
    const auto near = [](double a, double b, double tol) {
        return std::abs(a - b) <= tol;
    };
    if (m.width != 4096 || m.height != 3072 ||
        !near(m.fx, 1653.182373, 1e-3) || !near(m.fy, 1651.603638, 1e-3) ||
        !near(m.cx, 2072.093506, 1e-3) || !near(m.cy, 1555.526367, 1e-3) ||
        !near(m.outputScale, 1.0, 1e-12))
        return false;
    for (size_t i = 0; i < k.size(); ++i)
        if (!near(m.k[i], k[i], 1e-6)) return false;
    return true;
}

// DNG 1.6 WarpRectilinear2 (id 14). Fit offline to sourcePixel() using
// least squares on the same 65 x 49 continuous-coordinate grid as the old
// fit, with kr0=1, kr1=0, and an L2 regularization multiplier of 0.01 on the remaining radial
// coefficients in pixel-error units. This keeps the high-order coefficients
// small enough to avoid severe cancellation even in float implementations.
// One coefficient set, radius [0,1], ordinary (not reciprocal) radial.
void appendOppoUwWarp2(std::vector<uint8_t>& params,
                       const rawrcam::geometry::LensDistortionModel& scaled) {
    constexpr std::array<double, 15> kr{
        1.0, 0.0, 0.34683923899668195, -4.895417050027339,
        20.401719714752705, -23.02816741922891, -52.73939360910571,
        132.86825891301498, 2.220097927308937, -157.8718511064727,
        -35.28041885766229, 171.04407074078966, 87.31353925803705,
        -226.59108599551539, 86.12676914376544};
    be32(params, 1);
    for (double v : kr) beDouble(params, v);
    beDouble(params, -0.0003601921248923189);
    beDouble(params, -0.0003754972915047538);
    beDouble(params, 0.0);  // min_valid_radius
    beDouble(params, 1.0);  // max_valid_radius
    beDouble(params, (scaled.cx + 0.5) / scaled.width);
    beDouble(params, (scaled.cy + 0.5) / scaled.height);
    be32(params, 0);  // reciprocalRadial
}

// GainMap params for one channel; returns false on invalid input.
bool appendGainMapChannel(std::vector<uint8_t>& params, const DngGainMapArea& area, int channel, uint32_t mapRows,
                          uint32_t mapCols, const std::vector<float>& interleaved) {
    const auto src = rawrcam::geometry::cfaColorIndices(area.storedPattern);
    // Phase of `channel` (0=R,1=Ge,2=Go,3=B) within ActiveArea origin.
    int want = -1;
    uint32_t pr = 0, pc = 0;
    for (uint32_t r = 0; r < 2; ++r)
        for (uint32_t c = 0; c < 2; ++c) {
            const uint8_t color = src[((r + (area.top & 1u)) & 1u) * 2u + ((c + (area.left & 1u)) & 1u)];
            if (channel == 0 && color == 0) {
                want = 0;
                pr = r;
                pc = c;
            }
            if (channel == 3 && color == 2) {
                want = 3;
                pr = r;
                pc = c;
            }
            if (channel == 1 && color == 1 && r == 0) {
                want = 1;
                pr = r;
                pc = c;
            }
            if (channel == 2 && color == 1 && r == 1) {
                want = 2;
                pr = r;
                pc = c;
            }
        }
    if (want != channel) return false;
    const double spacingH = 1.0 / double(mapCols - 1u);
    const double spacingV = 1.0 / double(mapRows - 1u);
    be32(params, pr);
    be32(params, pc);
    be32(params, area.height);
    be32(params, area.width);
    be32(params, 0);  // plane
    be32(params, 1);  // planes
    be32(params, 2);  // rowPitch
    be32(params, 2);  // colPitch
    be32(params, mapRows);
    be32(params, mapCols);
    beDouble(params, spacingV);
    beDouble(params, spacingH);
    beDouble(params, 0.0);
    beDouble(params, 0.0);
    be32(params, 1);  // mapPlanes
    for (uint32_t y = 0; y < mapRows; ++y)
        for (uint32_t x = 0; x < mapCols; ++x)
            beFloat(params, interleaved[(size_t(y) * mapCols + x) * 4u + size_t(channel)]);
    return true;
}

// One map per colour plane of a linear RGB image, in a single opcode; the two green maps are averaged.
void appendLinearGainMap(std::vector<uint8_t>& params, const DngGainMapArea& area, uint32_t mapRows, uint32_t mapCols,
                         const std::vector<float>& interleaved) {
    for (const uint32_t v : {0u, 0u, area.height, area.width /* within ActiveArea */, 0u /* plane */,
                             3u /* planes */, 1u /* rowPitch */, 1u /* colPitch */, mapRows, mapCols})
        be32(params, v);
    beDouble(params, 1.0 / double(mapRows - 1u));
    beDouble(params, 1.0 / double(mapCols - 1u));
    beDouble(params, 0.0);
    beDouble(params, 0.0);
    be32(params, 3);  // mapPlanes
    for (size_t i = 0; i < size_t(mapRows) * mapCols; ++i) {
        const float* gain = interleaved.data() + i * 4u;
        beFloat(params, gain[0]);
        beFloat(params, 0.5f * (gain[1] + gain[2]));
        beFloat(params, gain[3]);
    }
}

}  // namespace

bool appendLensShadingGainMaps(TinyDngWriteParams& p, const rawrcam::metadata::FrameMetadataSnapshot& metadata,
                               const DngGainMapArea& area, std::string* error) {
    const auto& ls = metadata.lensShadingMap;
    const uint32_t cols = metadata.lensShadingMapWidth;
    const uint32_t rows = metadata.lensShadingMapHeight;
    const uint64_t points = uint64_t(cols) * uint64_t(rows);
    bool valid = cols >= 2 && rows >= 2 && points <= 65536u && ls.size() == size_t(points) * 4u;
    if (valid)
        for (float v : ls)
            if (!std::isfinite(v) || v < 1.0f) {
                valid = false;
                break;
            }
    if (!valid) {
        if (error) *error = "lens shading: invalid gain map";
        return false;
    }
    const int maps = area.linear ? 1 : 4;
    if (area.linear) {
        std::vector<uint8_t> params;
        appendLinearGainMap(params, area, rows, cols, ls);
        p.opcodeParams.push_back(std::move(params));
    } else for (int ch = 0; ch < 4; ++ch) {
        std::vector<uint8_t> params;
        if (!appendGainMapChannel(params, area, ch, rows, cols, ls)) {
            if (error) *error = "lens shading: CFA phase resolution failed";
            return false;
        }
        p.opcodeParams.push_back(std::move(params));
    }
    p.opcodes.reserve(size_t(maps));
    for (int ch = 0; ch < maps; ++ch) {
        tinydng_opcode op{};
        op.list = 2;
        op.id = 9;
        op.version = 0x01030000u;
        op.flags = 1;  // optional, matches legacy writer policy
        op.params = p.opcodeParams[size_t(ch)].data();
        op.params_size = p.opcodeParams[size_t(ch)].size();
        p.opcodes.push_back(op);
    }
    p.raw.opcodes = p.opcodes.data();
    p.raw.opcode_count = p.opcodes.size();
    return true;
}

bool appendLensDistortionWarp(TinyDngWriteParams& p, const rawrcam::geometry::LensDistortionModel& model,
                              uint32_t width, uint32_t height, std::string* error) {
    const bool extended = matchesOppoUwCalibration(model);
    std::vector<uint8_t> params;
    if (extended) {
        const auto scaled = rawrcam::geometry::scaledTo(model, width, height);
        if (!scaled) {
            if (error) *error = "lens distortion: calibration does not fit " + std::to_string(width) + "x" +
                                std::to_string(height);
            return false;
        }
        appendOppoUwWarp2(params, *scaled);
    } else {
        const auto fit = rawrcam::geometry::fitWarpRectilinear(model, width, height);
        if (!fit) {
            if (error) *error = "lens distortion: calibration does not fit " + std::to_string(width) + "x" +
                                std::to_string(height);
            return false;
        }
        be32(params, 1);  // planes: one set for all
        for (double k : fit->kr) beDouble(params, k);
        for (double k : fit->kt) beDouble(params, k);
        beDouble(params, fit->center[0]);
        beDouble(params, fit->center[1]);
    }
    p.opcodeParams.push_back(std::move(params));
    tinydng_opcode op{};
    op.list = 3;
    // Exactly one warp: an old reader may skip opcode 14, but must not apply
    // the known-bad legacy approximation as a second correction.
    op.id = extended ? 14u : 1u;
    op.version = extended ? 0x01060000u : 0x01030000u;
    op.flags = 1;  // optional: readers without it still render, uncorrected
    op.params = p.opcodeParams.back().data();
    op.params_size = p.opcodeParams.back().size();
    p.opcodes.push_back(op);
    // Pushing may move earlier params/opcodes: rebind them all, index-aligned.
    for (size_t i = 0; i < p.opcodes.size(); ++i) {
        p.opcodes[i].params = p.opcodeParams[i].data();
        p.opcodes[i].params_size = p.opcodeParams[i].size();
    }
    p.raw.opcodes = p.opcodes.data();
    p.raw.opcode_count = p.opcodes.size();
    return true;
}

}  // namespace rawrcam::encoding::dng

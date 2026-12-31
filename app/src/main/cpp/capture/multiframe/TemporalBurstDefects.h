#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <future>
#include <limits>
#include <stdexcept>

#include "capture/BurstLimits.h"
#include "capture/multiframe/BurstDefectCorrection.h"

namespace rawrcam::capture::multiframe {

// Full-burst detector inspired by upstream RAWR #257 (2e66597b):
// unaligned same-sensor temporal mean, four spatial rules, noise-scaled dim
// outliers. Frame keeps the journal/private-upload architecture. Unlike the
// upstream GPU list, the CPU implementation removes the highest temporal
// sample (one-off impulses), normalizes each phase/frame, deduplicates sites,
// and keeps all working storage bounded by a row band, not burst length.
struct TemporalDefectNoise {
    // Normalized variance = alpha * signal + beta, per frame.
    float alpha = 1.80710882e-4f;
    float beta = 3.1937599182128e-6f;
    bool profiled = false;
};
// The callback must support concurrent positional reads into disjoint outputs.
using DefectWindowReader =
    std::function<void(std::size_t, uint32_t, uint32_t, std::vector<uint8_t>&)>;

namespace temporal_detail {
constexpr float steps = 959.0f;
constexpr uint32_t halo = 8;
constexpr std::size_t maxBandPixels = 512 * 1024;
constexpr unsigned maxWorkers = 4;
constexpr std::size_t maxFrames = rawrcam::capture::kMaxBurstFrames;  // journal limit, not sample cap
constexpr std::array<std::pair<int, int>, 8> same{{
    {-2, -2}, {0, -2}, {2, -2}, {-2, 0}, {2, 0}, {-2, 2}, {0, 2}, {2, 2}}};

struct MeanView {
    const std::vector<float>& mean;
    int w, h;
    int greenParity;
    float sensitivityScale;
    float noiseAlpha, noiseBeta, measuredDarkSigma;
    unsigned count;
    float at(int x, int y) const { return mean[std::size_t(y) * w + x]; }
    bool inside(int x, int y, int border) const {
        return x >= border && y >= border && x < w - border && y < h - border;
    }
    std::array<float, 8> ring(int x, int y) const {
        std::array<float, 8> n{};
        for (std::size_t i = 0; i < n.size(); ++i)
            n[i] = at(x + same[i].first, y + same[i].second);
        return n;
    }
    float median(int x, int y) const {
        auto n = ring(x, y);
        std::sort(n.begin(), n.end());
        return (n[3] + n[4]) * 0.5f;
    }
    float noise(float med) const {
        const float modeled = steps * std::sqrt(std::max(0.0f, noiseAlpha * std::max(0.0f, med) / steps + noiseBeta));
        // The local temporal MAD protects against absent/underestimated profiles.
        return std::max(modeled, measuredDarkSigma) / std::sqrt(float(count));
    }
    float need(int x, int y, float med) const {
        const bool green = ((x + y) & 1) == greenParity;
        return sensitivityScale * std::max(green ? 1.5f : 0.8f, (green ? 9.0f : 5.0f) * noise(med));
    }
};

struct XY {
    int x, y;
    bool operator==(const XY& b) const { return x == b.x && y == b.y; }
};

// A connected 3-4 site island; a fifth site rejects the group. Every member
// must show a positive same-phase residual beyond its noise, not just light
// from a neighbouring CFA channel. Eligibility and halo avoid out-of-bounds.
template<class Add>
void island(const MeanView& p, int x, int y, float v, const std::array<float, 8>& n,
            float med, Add&& add) {
    if (!p.inside(x, y, 8) || v <= 5.0f || v - n[6] <= 5.0f ||
        v - n[6] <= 2.0f * (n[6] - n[0]) || v - med <= p.need(x, y, med)) return;
    const float e = v - n[6];
    std::array<XY, 4> group{};
    group[0] = {x, y};
    unsigned size = 1;
    for (unsigned k = 0; k < size; ++k) {
        for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
            if (!dx && !dy) continue;
            const XY t{group[k].x + dx, group[k].y + dy};
            if (std::find(group.begin(), group.begin() + size, t) != group.begin() + size) continue;
            const float m = p.median(t.x, t.y);
            const float rise = p.at(t.x, t.y) - m;
            if (rise <= std::max({1.0f, e * 0.05f, p.need(t.x, t.y, m)})) continue;
            if (size == group.size()) return;
            group[size++] = t;
        }
    }
    if (size >= 3) for (unsigned k = 0; k < size; ++k) add(group[k].x, group[k].y);
}

template<class Add>
void detect(const MeanView& p, int x, int y, Add&& add) {
    // The weakest permitted rise is 0.8 steps. Negative normalized blacks
    // are retained in the mean, so do not simply reject v <= 0.8.
    const float v = p.at(x, y);
    auto n = p.ring(x, y);
    unsigned below = 0;
    for (float u : n) below += (v - u > 0.8f);
    // A truly isolated candidate must exceed most same-phase neighbours.
    if (below < 5) return;
    std::sort(n.begin(), n.end());
    const float med = (n[3] + n[4]) * 0.5f;
    const float e = v - med;
    if (e <= p.need(x, y, med)) return;

    // Dim dot, conservative on greens and when temporal noise is high.
    if (p.inside(x, y, 4) && med < 8.0f) {
        unsigned high = 0, touching = 0;
        for (float u : n) high += u - med >= 0.5f * e;
        if (high == 0) {  // a single strong same-phase neighbour can be the end of a real line
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                touching += p.at(x + dx, y + dy) - p.median(x + dx, y + dy) > 0.35f * e;
            }
            if (touching <= 1) add(x, y);
        }
    }
    if (v <= 5.0f) return;

    // Small clusters (including remosaic-like 2x2 groups).
    island(p, x, y, v, n, med, add);

    // Isolated bright point: the whole 5x5 neighbourhood must be quiet,
    // not just same-phase pixels. This rejects many real edges and lights.
    if (p.inside(x, y, 4) && v - n.back() > 5.0f) {
        float top = n.back(), low = n.front();
        for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) {
            if (!dx && !dy) continue;
            const float u = p.at(x + dx, y + dy);
            top = std::max(top, u); low = std::min(low, u);
        }
        const float rise = v - top;
        if (rise > 5.0f && rise > 2.0f * (top - low)) {
            unsigned touching = 0;
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                touching += p.at(x + dx, y + dy) - p.median(x + dx, y + dy) > 0.25f * rise;
            }
            if (touching <= 1) add(x, y);
        }
    }

    // Dark-surround rule after upstream/Paulo Goncalves, at most one
    // touching partner. Require that partner to be a real outlier itself.
    if (v <= 6.0f || 3.0f * std::max(2.0f, n.back()) >= v) return;
    XY partner{x, y};
    unsigned partners = 0;
    for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
        if (!dx && !dy) continue;
        const float u = std::max(2.0f, p.at(x + dx, y + dy));
        if (3.0f * u < v) continue;
        if (u > v || ++partners > 1) return;
        partner = {x + dx, y + dy};
    }
    // Also disallow bright pixels on the rest of the 5x5 surround (the
    // upstream rule examines cross-phase sites as well).
    for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) {
        if (std::abs(dx) != 2 && std::abs(dy) != 2) continue;
        if (3.0f * std::max(2.0f, p.at(x + dx, y + dy)) >= v) return;
    }
    if (partners) {
        if (!p.inside(partner.x, partner.y, 2)) return;
        const auto m = p.median(partner.x, partner.y);
        if (p.at(partner.x, partner.y) - m <= p.need(partner.x, partner.y, m)) return;
        add(partner.x, partner.y);
    }
    add(x, y);
}

inline bool validNoise(const TemporalDefectNoise& n) {
    return std::isfinite(n.alpha) && std::isfinite(n.beta) && n.alpha >= 0.0f && n.beta >= 0.0f &&
        n.alpha <= 1.0f && n.beta <= 1.0f;
}
}  // namespace temporal_detail

// Match the existing app's Camera2 S/O -> normalized variance conversion.
// Keep the upper envelope of all valid phases/frames; temporal measurements
// independently guard against profiles that underestimate the actual noise.
inline void accumulateTemporalDefectNoise(TemporalDefectNoise& noise,
                                         const develop::BayerDefectPlane& plane,
                                         const std::vector<double>& profile) noexcept {
    if (profile.size() < 8u) return;
    for (unsigned phase = 0; phase < 4u; ++phase) {
        const double black = plane.blackByPhase[phase], range = plane.white - black;
        if (!(range > 0)) continue;
        const double a = profile[phase * 2u] / range;
        const double b = (profile[phase * 2u] * black + profile[phase * 2u + 1u]) / (range * range);
        if (!(std::isfinite(a) && std::isfinite(b) && a >= 0 && b >= 0 && a <= 1 && b <= 1)) continue;
        if (!noise.profiled) noise = {float(a), float(b), true};
        else { noise.alpha = std::max(noise.alpha, float(a)); noise.beta = std::max(noise.beta, float(b)); }
    }
}

inline BurstDefectPlan discoverTemporalBurstDefects(
    const std::vector<develop::BayerDefectPlane>& planes, std::size_t reference,
    develop::BayerDefectSensitivity sensitivity, uint32_t cfa, TemporalDefectNoise model,
    const DefectWindowReader& read, unsigned workers = temporal_detail::maxWorkers) noexcept {
    using namespace develop;
    using namespace temporal_detail;
    BurstDefectPlan plan;
    if (sensitivity == BayerDefectSensitivity::Off) return plan;
    plan.status = BayerDefectStatus::InvalidInput;
    if (reference >= planes.size() || planes.size() > maxFrames || !read || cfa > 3 ||
        !burstDefectEligible(planes[reference].width, planes[reference].height, planes.size(), false, sensitivity))
        return plan;
    const auto& base = planes[reference];
    for (const auto& p : planes) {
        if (p.width != base.width || p.height != base.height || p.rowStrideBytes != uint64_t(p.width) * 2u ||
            p.cfaBlock != 1u || !std::isfinite(p.white) || p.white > 65535.0f) return plan;
        for (float b : p.blackByPhase)
            if (!std::isfinite(b) || b < 0.0f || p.white - b < 1.0f) return plan;
    }
    if (!validNoise(model)) model = {};
    // Limits include halo. At most four workers, each uses two float bands,
    // a packed RAW16 band, a small histogram and a bounded site vector.
    const int w = int(base.width);
    // Extremely narrow or wide corrupt/recovered geometry must not cause
    // scratch growth; real supported sensors are well below this width.
    if (w > 16384) return plan;
    const uint32_t bandRows = std::max(2u, uint32_t(maxBandPixels / base.width) & ~1u);
    const uint32_t bands = (base.height + bandRows - 1u) / bandRows;
    workers = std::max(1u, std::min({workers, maxWorkers, bands}));
    const float strength = sensitivity == BayerDefectSensitivity::High ? 1.0f :
                           sensitivity == BayerDefectSensitivity::Medium ? 1.5f : 2.0f;
    try {
        std::atomic<uint32_t> next{0};
        std::atomic<bool> stop{false};
        std::atomic<std::size_t> totalSites{0};
        // Each worker returns sorted unique band candidates. Ownership of a
        // site belongs to its centre row, even if a neighbouring seed emits
        // the site. Scan overlapping halo seeds and filter output by owner.
        const auto run = [&]() {
            std::vector<uint32_t> found;
            std::vector<uint8_t> raw;
            std::vector<float> sum, peak, prev;
            for (;;) {
                const uint32_t band = next.fetch_add(1);
                if (band >= bands || stop.load()) break;
                const uint32_t first = band * bandRows, last = std::min(base.height, first + bandRows);
                // Seeds up to 3 rows outside owned rows may emit a member of
                // a 4-site island. Keep a further halo for their spatial reads.
                const uint32_t y0 = first > 2 * halo ? first - 2 * halo : 0u;
                const uint32_t y1 = std::min(base.height, last + 2 * halo);
                const uint32_t rows = y1 - y0;
                const std::size_t size = std::size_t(w) * rows;
                sum.assign(size, 0.0f);
                peak.assign(size, -std::numeric_limits<float>::infinity());
                // A robust temporal dark noise estimate from sparse adjacent
                // frames (sample both Bayer phases every 16 rows/columns).
                std::array<unsigned, 512> hist{};
                std::size_t noiseSamples = 0;
                prev.clear();
                for (std::size_t f = 0; f < planes.size(); ++f) {
                    if (stop.load()) return found;
                    read(f, y0, rows, raw);
                    if (raw.size() != size * 2u) throw std::runtime_error("temporal defect short read");
                    const auto& p = planes[f];
                    std::array<float, 4> scale{};
                    for (unsigned phase = 0; phase < 4; ++phase)
                        scale[phase] = steps / (p.white - p.blackByPhase[phase]);
                    for (uint32_t y = 0; y < rows; ++y) {
                        const unsigned phase = ((y + y0) & 1u) * 2u;
                        const std::size_t row = std::size_t(y) * w;
                        // Process two Bayer phases per iteration (compiler
                        // can vectorize the constant phase gains).
                        const auto update = [&](std::size_t i, float black, float gain) {
                            const uint16_t code = uint16_t(raw[i * 2u] | (uint16_t(raw[i * 2u + 1u]) << 8u));
                            const float v = (float(code) - black) * gain;
                            sum[i] += v;
                            peak[i] = std::max(peak[i], v);
                        };
                        uint32_t x = 0;
                        for (; x + 1u < base.width; x += 2u) {
                            update(row + x, p.blackByPhase[phase], scale[phase]);
                            update(row + x + 1u, p.blackByPhase[phase + 1u], scale[phase + 1u]);
                        }
                        if (x < base.width) update(row + x, p.blackByPhase[phase], scale[phase]);
                    }
                    std::size_t k = 0;
                    for (uint32_t y = 0; y < rows; y += 16u) for (uint32_t x = 0; x < base.width; x += 16u)
                        for (uint32_t dy = 0; dy < 2u && y + dy < rows; ++dy)
                            for (uint32_t dx = 0; dx < 2u && x + dx < base.width; ++dx) {
                                const auto i = std::size_t(y + dy) * w + x + dx;
                                const unsigned c = (((y + dy + y0) & 1u) * 2u) + ((x + dx) & 1u);
                                const uint16_t code = uint16_t(raw[i * 2u] | (uint16_t(raw[i * 2u + 1u]) << 8u));
                                const float v = (float(code) - p.blackByPhase[c]) * scale[c];
                                if (f == 0) prev.push_back(v);
                                else {
                                    if ((v + prev[k]) * 0.5f < 16.0f) {
                                        const auto bin = unsigned(std::min(511.0f, std::abs(v - prev[k]) * 4.0f));
                                        ++hist[bin]; ++noiseSamples;
                                    }
                                    prev[k] = v;
                                }
                                ++k;
                            }
                }
                const auto count = unsigned(planes.size() - 1u);
                const float inv = 1.0f / float(count);
                for (std::size_t i = 0; i < size; ++i) sum[i] = (sum[i] - peak[i]) * inv;
                float sigma = 0.0f;
                if (noiseSamples >= 32u) {
                    std::size_t seen = 0;
                    for (unsigned bin = 0; bin < hist.size(); ++bin) {
                        seen += hist[bin];
                        if (seen * 2u >= noiseSamples) {
                            sigma = (float(bin) + 0.5f) / (4.0f * 0.95387255f);
                            break;
                        }
                    }
                }
                // A median of quantized temporal differences is uncertain
                // without a camera profile. Allow extra margin for noise in
                // the spatial-median estimate, especially on 10-bit inputs.
                if (!model.profiled) sigma *= 1.25f;
                const float beta = model.profiled || noiseSamples < 32u ? model.beta : 0.0f;
                MeanView view{sum, w, int(rows), (cfa == 0 || cfa == 3) ? 1 : 0, strength,
                              model.alpha, beta, sigma, count};
                std::vector<uint32_t> local;
                // Bitset makes the bound apply to unique coordinates, not
                // repeated emissions (e.g. one cluster found by four seeds).
                std::vector<bool> marked(std::size_t(last - first) * w, false);
                const auto add = [&](int x, int y) {
                    const uint32_t globalY = y0 + uint32_t(y);
                    if (globalY < first || globalY >= last || !view.inside(x, y, 2)) return;
                    const auto j = std::size_t(globalY - first) * w + x;
                    if (marked[j]) return;
                    marked[j] = true;
                    if (totalSites.fetch_add(1) >= kBayerDefectMaxSites) { stop.store(true); return; }
                    local.push_back(globalY * base.width + uint32_t(x));
                };
                const int begin = std::max(2, int(first - y0) - 3);
                const int end = std::min(int(rows) - 2, int(last - y0) + 3);
                for (int y = begin; y < end && !stop.load(); ++y)
                    for (int x = 2; x < w - 2; ++x) detect(view, x, y, add);
                found.insert(found.end(), local.begin(), local.end());
            }
            return found;
        };
        std::vector<std::future<std::vector<uint32_t>>> tasks;
        for (unsigned i = 0; i < workers; ++i) tasks.push_back(std::async(std::launch::async, run));
        for (auto& task : tasks) {
            auto part = task.get();
            plan.sites.insert(plan.sites.end(), part.begin(), part.end());
        }
        if (stop.load()) {
            plan.sites.clear();
            plan.status = BayerDefectStatus::CandidateLimit;
            return plan;
        }
        std::sort(plan.sites.begin(), plan.sites.end());
        plan.sites.erase(std::unique(plan.sites.begin(), plan.sites.end()), plan.sites.end());
        plan.framesScanned = planes.size();
        plan.fullScans = 1;  // one complete temporal-image scan (banded)
        plan.candidates = plan.sites.size();
        plan.temporalConfirmed = true;
        plan.status = BayerDefectStatus::Ok;
        return plan;
    } catch (...) {
        plan.sites.clear();
        plan.status = BayerDefectStatus::ResourceFailure;
        return plan;
    }
}

}  // namespace rawrcam::capture::multiframe

#include "develop/BayerDefectCorrection.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <future>
#include <limits>
#include <utility>

namespace rawrcam::develop {
namespace {

// Spatial hot/dead thresholds adapted from apos-fandango/rawr-xiaomi14u
// HotPixelConceal.cpp / HotPixelRule.h (6ecad439); adjacent-pair idea from
// utalpt/rawr (dd23082f), credited to Paulo Gonçalves in X14U's source.
// RAWR Frame uses phase-normalized samples, mutual pair checks, bounded
// workers and deterministic sparse repair instead of the donors' in-place scans.
struct Rule {
    float floor;
    float ratio;
};
Rule ruleFor(BayerDefectSensitivity sensitivity) noexcept {
    switch (sensitivity) {
        case BayerDefectSensitivity::Low: return {0.030f, 3.0f};
        case BayerDefectSensitivity::Medium: return {0.015f, 2.0f};
        case BayerDefectSensitivity::High: return {0.008f, 1.6f};
        case BayerDefectSensitivity::Off: break;
    }
    return {0.030f, 3.0f};
}

BayerDefectStatus checkPlane(const uint8_t* raw, std::size_t bytes, const BayerDefectPlane& p) noexcept {
    if (p.cfaBlock != 1u) return BayerDefectStatus::UnsupportedCfa;
    constexpr auto kMaxDimension = uint32_t(std::numeric_limits<int>::max() - 8);
    const uint64_t pixels = uint64_t(p.width) * p.height;
    const uint64_t stride = uint64_t(p.width) * 2u;
    if (!p.width || !p.height || p.width > kMaxDimension || p.height > kMaxDimension ||
        pixels > std::numeric_limits<uint32_t>::max() || stride != p.rowStrideBytes ||
        (!raw || uint64_t(bytes) != pixels * 2u))
        return BayerDefectStatus::InvalidInput;
    return BayerDefectStatus::Ok;
}

uint16_t readSample(const uint8_t* bytes, uint32_t index) noexcept {
    const std::size_t at = std::size_t(index) * 2u;
    return uint16_t(uint16_t(bytes[at]) | (uint16_t(bytes[at + 1]) << 8u));
}
void writeSample(uint8_t* bytes, uint32_t index, uint16_t value) noexcept {
    const std::size_t at = std::size_t(index) * 2u;
    bytes[at] = uint8_t(value);
    bytes[at + 1] = uint8_t(value >> 8u);
}

struct ScanPlane {
    const uint8_t* raw;
    const BayerDefectPlane& plane;
    std::array<float, 4> invRange{};
    uint32_t index(int x, int y) const noexcept {
        return uint32_t(y) * plane.width + uint32_t(x);
    }
    float at(int x, int y) const noexcept {
        const unsigned phase = (unsigned(x) & 1u) + 2u * (unsigned(y) & 1u);
        return (float(readSample(raw, index(x, y))) - plane.blackByPhase[phase]) * invRange[phase];
    }
    bool interior(int x, int y) const noexcept {
        return x >= 2 && y >= 2 && x + 2 < int(plane.width) && y + 2 < int(plane.height);
    }
};

constexpr std::array<std::pair<int, int>, 8> kSame{
    {{-2, 0}, {2, 0}, {0, -2}, {0, 2}, {-2, -2}, {2, -2}, {-2, 2}, {2, 2}}};
constexpr std::array<std::pair<int, int>, 8> kNear{
    {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}}};

template <std::size_t N, class Pred>
bool allNeighbours(const ScanPlane& p, int x, int y, const std::array<std::pair<int, int>, N>& offsets,
                   Pred predicate) noexcept {
    for (const auto& o : offsets)
        if (!predicate(p.at(x + o.first, y + o.second))) return false;
    return true;
}

// A two-site candidate is deliberately stricter than the isolated rule:
// both sites must be bright, have quiet same-phase rings, and see exactly
// each other (no third bright adjacent site). It still cannot prove a defect
// without independent exposures or a dark-frame calibration.
bool pairPartner(const ScanPlane& p, int x, int y, float v, const Rule& rule, int& px, int& py) noexcept {
    if (!p.interior(x, y) || v <= std::max(rule.floor, 20.0f / 959.0f)) return false;
    const float limit = v / 3.0f;
    // Both partners must also pass the outer same-phase test independently;
    // otherwise only the brighter member could enter the sorted candidate list.
    const float sameLimit = std::min(limit, (v - rule.floor) / rule.ratio);
    if (!allNeighbours(p, x, y, kSame, [sameLimit](float n) { return n < sameLimit; })) return false;
    unsigned count = 0;
    for (const auto& o : kNear) {
        const int nx = x + o.first, ny = y + o.second;
        if (p.at(nx, ny) < limit) continue;
        if (++count > 1u) return false;
        px = nx;
        py = ny;
    }
    return count == 1u && p.interior(px, py);
}

bool isCandidate(const ScanPlane& p, int x, int y, const Rule& rule, const BayerDefectOptions& options) noexcept {
    const float v = p.at(x, y);
    if (v > rule.floor) {
        const float limit = (v - rule.floor) / rule.ratio;
        const auto below = [limit](float n) { return n < limit; };
        // Check horizontal neighbours first (rapid reject for most real textures).
        if (allNeighbours(p, x, y, kSame, below)) {
            // Inspect the entire immediate neighbourhood, including diagonals,
            // rather than only the four cardinal sites.
            if (allNeighbours(p, x, y, kNear, below)) return true;
            if (options.detectPairs) {
                int px = 0, py = 0, backX = 0, backY = 0;
                if (pairPartner(p, x, y, v, rule, px, py) &&
                    pairPartner(p, px, py, p.at(px, py), rule, backX, backY) &&
                    backX == x && backY == y)
                    return true;
            }
        }
    }
    if (options.detectDead) {
        constexpr float deadFloor = 0.015f;
        constexpr float deadRatio = 0.35f;
        const float need = std::max(4.0f * deadFloor, v / deadRatio);
        return allNeighbours(p, x, y, kSame, [need](float n) { return n > need; }) &&
               allNeighbours(p, x, y, kNear, [v](float n) { return n > 0.0f && v < deadRatio * n; });
    }
    return false;
}

struct Site {
    uint32_t index;
    bool cluster;
};

}  // namespace

BayerDefectScan detectBayerDefects(const std::vector<uint8_t>& raw16, const BayerDefectPlane& plane,
                                  BayerDefectOptions options) noexcept {
    if (options.sensitivity == BayerDefectSensitivity::Off) return {BayerDefectStatus::Disabled, {}};
    const auto status = checkPlane(raw16.data(), raw16.size(), plane);
    if (status != BayerDefectStatus::Ok) return {status, {}};
    if (!options.maxSites || options.maxSites > kBayerDefectMaxSites ||
        !(std::isfinite(plane.white) && plane.white > 0.0f && plane.white <= 65535.0f))
        return {BayerDefectStatus::InvalidInput, {}};
    ScanPlane p{raw16.data(), plane};
    for (unsigned i = 0; i < 4; ++i) {
        const float b = plane.blackByPhase[i];
        if (!std::isfinite(b) || b < 0.0f || plane.white - b < 1.0f)
            return {BayerDefectStatus::InvalidInput, {}};
        p.invRange[i] = 1.0f / (plane.white - b);
    }
    if (plane.width < 5 || plane.height < 5) return {BayerDefectStatus::Ok, {}};

    try {
        const Rule rule = ruleFor(options.sensitivity);
        const unsigned rows = plane.height - 4;
        const unsigned workers = std::max(1u, std::min({options.workers, kBayerDefectMaxWorkers, rows}));
        std::atomic<std::size_t> count{0};
        std::atomic<bool> limit{false};
        const auto scanRows = [&](unsigned worker) {
            std::vector<uint32_t> found;
            const int y0 = 2 + int(uint64_t(rows) * worker / workers);
            const int y1 = 2 + int(uint64_t(rows) * (worker + 1u) / workers);
            for (int y = y0; y < y1 && !limit.load(std::memory_order_relaxed); ++y) {
                for (int x = 2; x + 2 < int(plane.width); ++x) {
                    if (!isCandidate(p, x, y, rule, options)) continue;
                    if (count.fetch_add(1u, std::memory_order_relaxed) >= options.maxSites) {
                        limit.store(true, std::memory_order_relaxed);
                        return found;
                    }
                    found.push_back(p.index(x, y));
                }
            }
            return found;
        };
        if (workers == 1u) {
            auto found = scanRows(0);
            if (limit.load(std::memory_order_relaxed)) return {BayerDefectStatus::CandidateLimit, {}};
            return {BayerDefectStatus::Ok, std::move(found)};
        }
        // Futures join their workers even if another launch or allocation throws.
        std::vector<std::future<std::vector<uint32_t>>> tasks;
        tasks.reserve(workers);
        for (unsigned i = 0; i < workers; ++i)
            tasks.emplace_back(std::async(std::launch::async, scanRows, i));
        std::vector<uint32_t> found;
        for (auto& task : tasks) {
            auto part = task.get();
            found.insert(found.end(), part.begin(), part.end());
        }
        if (limit.load(std::memory_order_relaxed)) return {BayerDefectStatus::CandidateLimit, {}};
        // Disjoint workers scan ascending row ranges and are collected in order.
        return {BayerDefectStatus::Ok, std::move(found)};
    } catch (...) {
        return {BayerDefectStatus::ResourceFailure, {}};
    }
}

BayerDefectScan recheckBayerDefects(const uint8_t* raw16, std::size_t bytes, const BayerDefectPlane& plane,
                                   const std::vector<uint32_t>& sites, BayerDefectOptions options) noexcept {
    if (options.sensitivity == BayerDefectSensitivity::Off) return {BayerDefectStatus::Disabled, {}};
    const auto status = checkPlane(raw16, bytes, plane);
    if (status != BayerDefectStatus::Ok) return {status, {}};
    if (!options.maxSites || options.maxSites > kBayerDefectMaxSites ||
        sites.size() > options.maxSites || !std::isfinite(plane.white) ||
        !(plane.white > 0.0f && plane.white <= 65535.0f))
        return {BayerDefectStatus::InvalidInput, {}};
    ScanPlane p{raw16, plane};
    for (unsigned i = 0; i < 4; ++i) {
        const float b = plane.blackByPhase[i];
        if (!std::isfinite(b) || b < 0.0f || plane.white - b < 1.0f)
            return {BayerDefectStatus::InvalidInput, {}};
        p.invRange[i] = 1.0f / (plane.white - b);
    }
    try {
        std::vector<uint32_t> found;
        found.reserve(sites.size());
        const auto rule = ruleFor(options.sensitivity);
        const auto pixels = uint64_t(plane.width) * plane.height;
        uint32_t last = 0;
        bool first = true;
        for (auto site : sites) {
            if (site >= pixels || (!first && site <= last)) return {BayerDefectStatus::InvalidInput, {}};
            last = site;
            first = false;
            const int x = int(site % plane.width), y = int(site / plane.width);
            if (p.interior(x, y) && isCandidate(p, x, y, rule, options)) found.push_back(site);
        }
        return {BayerDefectStatus::Ok, std::move(found)};
    } catch (...) {
        return {BayerDefectStatus::ResourceFailure, {}};
    }
}

BayerDefectRepair repairBayerDefects(std::vector<uint8_t>& raw16, const BayerDefectPlane& plane,
                                     const std::vector<uint32_t>& normalSites,
                                     const std::vector<uint32_t>& clusterSites) noexcept {
    return repairBayerDefects(raw16.data(), raw16.size(), plane, normalSites, clusterSites);
}

BayerDefectRepair repairBayerDefects(uint8_t* raw16, std::size_t bytes, const BayerDefectPlane& plane,

                                     const std::vector<uint32_t>& normalSites,
                                     const std::vector<uint32_t>& clusterSites) noexcept {
    const auto status = checkPlane(raw16, bytes, plane);
    if (status != BayerDefectStatus::Ok) return {status, 0, 0};
    if (normalSites.size() > kBayerDefectMaxSites || clusterSites.size() > kBayerDefectMaxSites - normalSites.size())
        return {BayerDefectStatus::CandidateLimit, 0, 0};
    if (normalSites.empty() && clusterSites.empty()) return {BayerDefectStatus::Ok, 0, 0};
    const uint64_t pixels = uint64_t(plane.width) * plane.height;
    try {
        std::vector<Site> sites;
        sites.reserve(normalSites.size() + clusterSites.size());
        for (const uint32_t i : normalSites) {
            if (i >= pixels) return {BayerDefectStatus::InvalidInput, 0, 0};
            sites.push_back({i, false});
        }
        for (const uint32_t i : clusterSites) {
            if (i >= pixels) return {BayerDefectStatus::InvalidInput, 0, 0};
            sites.push_back({i, true});
        }
        std::sort(sites.begin(), sites.end(), [](const Site& a, const Site& b) {
            if (a.index != b.index) return a.index < b.index;
            return a.cluster > b.cluster;  // cluster repair takes precedence
        });
        sites.erase(std::unique(sites.begin(), sites.end(), [](const Site& a, const Site& b) {
                        return a.index == b.index;
                    }), sites.end());
        const auto isMapped = [&sites](uint32_t index) {
            const auto it = std::lower_bound(sites.begin(), sites.end(), index,
                                             [](const Site& s, uint32_t i) { return s.index < i; });
            return it != sites.end() && it->index == index;
        };
        std::vector<std::pair<uint32_t, uint16_t>> replacements;
        replacements.reserve(sites.size());
        std::size_t skipped = 0;
        for (const auto& site : sites) {
            const int x = int(site.index % plane.width), y = int(site.index / plane.width);
            std::array<uint16_t, 24> samples{};
            std::size_t n = 0;
            const auto take = [&](int nx, int ny) {
                if (nx < 0 || ny < 0 || nx >= int(plane.width) || ny >= int(plane.height)) return;
                const uint32_t i = uint32_t(ny) * plane.width + uint32_t(nx);
                if (!isMapped(i)) samples[n++] = readSample(raw16, i);
            };
            if (!site.cluster) {
                take(x - 2, y);
                take(x + 2, y);
                take(x, y - 2);
                take(x, y + 2);
            }
            const auto ring = [&](int radius) {
                n = 0;
                for (int dy = -radius; dy <= radius; dy += 2)
                    for (int dx = -radius; dx <= radius; dx += 2)
                        if (std::abs(dx) == radius || std::abs(dy) == radius) take(x + dx, y + dy);
            };
            if (n < 2u) ring(4);
            if (n < 2u) ring(6);
            if (n < 2u) {
                ++skipped;
                continue;
            }
            std::sort(samples.begin(), samples.begin() + n);
            const uint16_t median = n & 1u ? samples[n / 2u]
                : uint16_t((unsigned(samples[n / 2u - 1u]) + unsigned(samples[n / 2u]) + 1u) / 2u);
            replacements.emplace_back(site.index, median);
        }
        // No allocations or fallible operations after this point.
        for (const auto& replacement : replacements) writeSample(raw16, replacement.first, replacement.second);
        return {BayerDefectStatus::Ok, replacements.size(), skipped};
    } catch (...) {
        return {BayerDefectStatus::ResourceFailure, 0, 0};
    }
}

}  // namespace rawrcam::develop

#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <iterator>
#include <vector>

#include "develop/BayerDefectCorrection.h"
#include "develop/HotPixelCalibration.h"

namespace rawrcam::capture::multiframe {

// Shared eligibility bound. Four-frame voting below is the legacy detector,
// retained for comparison/regressions, not invoked by the current journal path.
inline constexpr uint64_t kBurstDefectMaxPixels = 56'000'000u;
inline constexpr std::size_t kBurstDefectMaxScans = 4u;

inline bool burstDefectEligible(uint32_t width, uint32_t height, std::size_t frames, bool quad,
                                develop::BayerDefectSensitivity sensitivity) noexcept {
    using develop::BayerDefectSensitivity;
    return sensitivity != BayerDefectSensitivity::Off && !quad && frames >= 3u &&
           width >= 5u && height >= 5u && uint64_t(width) * height <= kBurstDefectMaxPixels;
}

struct BurstDefectPlan {
    develop::BayerDefectStatus status = develop::BayerDefectStatus::Disabled;
    std::size_t framesScanned = 0, fullScans = 0, candidates = 0;
    // Burst-local sites in post-ingress Bayer coordinates, not a learned map.
    std::vector<uint32_t> sites;
    // Temporal discovery already establishes evidence across the burst; do
    // not ask each noisy frame to pass the old high single-frame threshold.
    bool temporalConfirmed = false;
};

inline develop::BayerDefectOptions burstDefectOptions(develop::BayerDefectSensitivity sensitivity) noexcept {
    develop::BayerDefectOptions opt;
    opt.sensitivity = sensitivity;
    opt.detectDead = false;
    return opt;
}

// Reference, first, last, middle if distinct. All three must agree for a
// three-frame scan; >=3 votes out of four otherwise. Never retain RAW inputs.
inline BurstDefectPlan discoverBurstDefects(
    const std::vector<develop::BayerDefectPlane>& planes, std::size_t reference,
    develop::BayerDefectSensitivity sensitivity,
    const std::function<void(std::size_t, std::vector<uint8_t>&)>& read) noexcept {
    using namespace develop;
    BurstDefectPlan plan;
    if (sensitivity == BayerDefectSensitivity::Off) return plan;
    plan.status = BayerDefectStatus::InvalidInput;
    if (reference >= planes.size() || !read ||
        !burstDefectEligible(planes[reference].width, planes[reference].height, planes.size(), false, sensitivity))
        return plan;
    const auto& base = planes[reference];
    for (const auto& p : planes)
        if (p.width != base.width || p.height != base.height || p.rowStrideBytes != base.rowStrideBytes || p.cfaBlock != 1u)
            return plan;
    try {
        std::vector<std::size_t> sample;
        for (auto i : {reference, std::size_t(0), planes.size() - 1u, planes.size() / 2u})
            if (std::find(sample.begin(), sample.end(), i) == sample.end()) sample.push_back(i);
        // A reference at an endpoint/middle must not shrink the sample
        // below three (or four for larger bursts).
        for (std::size_t i = 0; sample.size() < std::min(planes.size(), kBurstDefectMaxScans); ++i)
            if (std::find(sample.begin(), sample.end(), i) == sample.end()) sample.push_back(i);
        std::vector<uint8_t> raw;
        std::vector<uint32_t> votes, seeds;
        // Pigeonhole: any 3-of-4 candidate must appear in the first
        // two samples, and any 3-of-3 candidate in the first sample.
        // Scan those full planes only; sparse recheck the union afterwards.
        const std::size_t fullScans = sample.size() - 2u;
        const auto options = burstDefectOptions(sensitivity);
        for (std::size_t k = 0; k < sample.size(); ++k) {
            const auto i = sample[k];
            if (k == fullScans) {
                std::sort(seeds.begin(), seeds.end());
                seeds.erase(std::unique(seeds.begin(), seeds.end()), seeds.end());
                if (seeds.size() > kBayerDefectMaxSites) {
                    plan.status = BayerDefectStatus::CandidateLimit;
                    return plan;
                }
                if (seeds.empty()) break;  // no 3-vote candidate can remain
            }
            read(i, raw);
            const bool full = k < fullScans;
            auto scan = full ? detectBayerDefects(raw, planes[i], options)
                             : recheckBayerDefects(raw.data(), raw.size(), planes[i], seeds, options);
            ++plan.framesScanned;
            if (full) ++plan.fullScans;
            if (scan.status != BayerDefectStatus::Ok) {
                plan.status = scan.status;
                return plan;
            }
            plan.candidates += scan.sites.size();
            if (full) seeds.insert(seeds.end(), scan.sites.begin(), scan.sites.end());
            votes.insert(votes.end(), scan.sites.begin(), scan.sites.end());
        }
        std::sort(votes.begin(), votes.end());
        for (auto it = votes.begin(); it != votes.end();) {
            const auto end = std::upper_bound(it, votes.end(), *it);
            if (end - it >= 3) {
                if (plan.sites.size() >= kBayerDefectMaxSites) {
                    plan.sites.clear();
                    plan.status = BayerDefectStatus::CandidateLimit;
                    return plan;
                }
                plan.sites.push_back(*it);
            }
            it = end;
        }
        plan.status = BayerDefectStatus::Ok;
        return plan;
    } catch (...) {
        plan.sites.clear();
        plan.status = BayerDefectStatus::ResourceFailure;
        return plan;
    }
}

// Legacy votes require a current-frame recheck. Temporally confirmed sites
// are repaired on every private frame; calibrated sites still get a recheck.
// Even row windows preserve Bayer phase. Omit the six-row artificial edges;
// normal merge-strip crossfades use the interior of overlapping windows.
inline develop::BayerDefectRepair repairBurstDefects(
    uint8_t* writable, std::size_t bytes, const develop::BayerDefectPlane& fullPlane,
    uint32_t y0, uint32_t rows, const BurstDefectPlan& plan,
    develop::BayerDefectSensitivity sensitivity,
    const std::vector<uint32_t>& calibrated = {}, std::size_t* mappedRechecked = nullptr) noexcept {
    using namespace develop;
    if (mappedRechecked) *mappedRechecked = 0;
    const bool autoOn = plan.status == BayerDefectStatus::Ok && !plan.sites.empty();
    if (sensitivity == BayerDefectSensitivity::Off || (!autoOn && calibrated.empty()))
        return {BayerDefectStatus::Disabled, 0, 0};
    const auto pixels = uint64_t(fullPlane.width) * fullPlane.height;
    if (!writable || !rows || y0 % 2u || uint64_t(y0) + rows > fullPlane.height ||
        fullPlane.width < 5u || fullPlane.cfaBlock != 1u || pixels > kBurstDefectMaxPixels ||
        fullPlane.rowStrideBytes != uint64_t(fullPlane.width) * 2u || uint64_t(fullPlane.width) * rows * 2u != bytes ||
        (autoOn && (plan.sites.size() > kBayerDefectMaxSites || plan.sites.back() >= pixels ||
        !std::is_sorted(plan.sites.begin(), plan.sites.end()) ||
        std::adjacent_find(plan.sites.begin(), plan.sites.end()) != plan.sites.end())) ||
        (!calibrated.empty() && !calibration::validSites(fullPlane.width, fullPlane.height, calibrated)))
        return {BayerDefectStatus::InvalidInput, 0, 0};
    try {
        const uint32_t begin = y0 * fullPlane.width;
        const uint32_t end = (y0 + rows) * fullPlane.width;
        auto plane = fullPlane;
        plane.height = rows;
        const auto localSites = [&](const std::vector<uint32_t>& sites) {
            std::vector<uint32_t> local;
            for (auto it = std::lower_bound(sites.begin(), sites.end(), begin);
                 it != sites.end() && *it < end; ++it) {
                const uint32_t row = (*it - begin) / fullPlane.width;
                if ((y0 && row < 6u) || (y0 + rows < fullPlane.height && row + 6u >= rows)) continue;
                local.push_back(*it - begin);
            }
            return local;
        };
        const auto recheck = [&](const std::vector<uint32_t>& sites, BayerDefectSensitivity level) {
            return recheckBayerDefects(writable, bytes, plane, localSites(sites), burstDefectOptions(level));
        };
        BayerDefectScan automatic, learned;
        if (autoOn) {
            if (plan.temporalConfirmed) automatic = {BayerDefectStatus::Ok, localSites(plan.sites)};
            else automatic = recheck(plan.sites, sensitivity);
        }
        if (!calibrated.empty()) learned = recheck(calibrated, BayerDefectSensitivity::High);
        if (autoOn && automatic.status != BayerDefectStatus::Ok && learned.status != BayerDefectStatus::Ok)
            return {automatic.status, 0, 0};
        if (!calibrated.empty() && learned.status != BayerDefectStatus::Ok && !autoOn)
            return {learned.status, 0, 0};
        // Both rechecks see original samples. Union once so overlapping
        // coordinates are fixed only once and are all excluded as neighbours.
        std::vector<uint32_t> selected;
        std::set_union(automatic.sites.begin(), automatic.sites.end(), learned.sites.begin(), learned.sites.end(),
                       std::back_inserter(selected));
        // Prefer the explicit map if the union would exceed the repair bound.
        if (mappedRechecked) *mappedRechecked = learned.sites.size();
        if (selected.size() > kBayerDefectMaxSites) selected = std::move(learned.sites);
        return repairBayerDefects(writable, bytes, plane, selected);
    } catch (...) {
        return {BayerDefectStatus::ResourceFailure, 0, 0};
    }
}

}  // namespace rawrcam::capture::multiframe

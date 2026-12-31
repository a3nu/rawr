#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rawrcam::develop {

// This core only accepts a tightly packed, little-endian Bayer RAW16 plane.
// cfaBlock describes the *actual stored samples*, not the originating sensor.
// Unknown and still-block-mosaiced inputs must not enter this path.
struct BayerDefectPlane {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t rowStrideBytes = 0;
    uint32_t cfaBlock = 0;
    // Row-major 2x2 Bayer phase order, not physical RGGB channel order.
    std::array<float, 4> blackByPhase{};
    float white = 0.0f;
};

enum class BayerDefectSensitivity : uint32_t { Off = 0, Low = 1, Medium = 2, High = 3 };
inline constexpr BayerDefectSensitivity bayerDefectSensitivityFromCode(uint32_t code) noexcept {
    return code <= static_cast<uint32_t>(BayerDefectSensitivity::High)
               ? static_cast<BayerDefectSensitivity>(code) : BayerDefectSensitivity::Off;
}
enum class BayerDefectStatus { Ok, Disabled, InvalidInput, UnsupportedCfa, CandidateLimit, ResourceFailure };

inline constexpr std::size_t kBayerDefectMaxSites = 200000;
inline constexpr unsigned kBayerDefectMaxWorkers = 4;

struct BayerDefectOptions {
    BayerDefectSensitivity sensitivity = BayerDefectSensitivity::Low;
    bool detectDead = true;
    bool detectPairs = true;
    std::size_t maxSites = kBayerDefectMaxSites;
    unsigned workers = kBayerDefectMaxWorkers;
};

struct BayerDefectScan {
    BayerDefectStatus status = BayerDefectStatus::InvalidInput;
    // Sorted, unique y * width + x indices in the *stored* plane.
    // Any non-Ok status always carries an empty list.
    std::vector<uint32_t> sites;
};

// X14U / 17U-inspired spatial candidate detection. No persistent learning;
// isolated real scene detail can be indistinguishable from a defective sample.
// Never changes the input. The caller must decide whether these candidates
// are appropriate for the desired output (not blindly write them into a DNG).
BayerDefectScan detectBayerDefects(const std::vector<uint8_t>& raw16, const BayerDefectPlane& plane,
                                  BayerDefectOptions options = {}) noexcept;

struct BayerDefectRepair {
    BayerDefectStatus status = BayerDefectStatus::InvalidInput;
    std::size_t replaced = 0;
    std::size_t skipped = 0;  // fewer than two clean same-phase neighbours
};

// Recheck a bounded list of already discovered sites on one current frame.
// Does not scan the full plane or mutate it; invalid lists fail closed.
BayerDefectScan recheckBayerDefects(const uint8_t* raw16, std::size_t bytes, const BayerDefectPlane& plane,
                                   const std::vector<uint32_t>& sites, BayerDefectOptions options) noexcept;

// Patch only app-owned samples. A normal defect uses the median of its
// nearest same-phase cardinal neighbours, with a wider-ring fallback.
// Warm/remosaic cluster sites use the radius-four same-phase ring first.
// All replacements are calculated from the unmodified plane and every
// mapped defect is excluded from neighbours. Duplicate/overlapping sites
// are unified; invalid coordinates or a capacity failure change nothing.
BayerDefectRepair repairBayerDefects(std::vector<uint8_t>& raw16, const BayerDefectPlane& plane,
                                     const std::vector<uint32_t>& normalSites,
                                     const std::vector<uint32_t>& clusterSites = {}) noexcept;

// Writable packed view for private upload buffers. The vector overload above
// delegates to this implementation; neither accepts a shared original.
BayerDefectRepair repairBayerDefects(uint8_t* raw16, std::size_t bytes, const BayerDefectPlane& plane,
                                    const std::vector<uint32_t>& normalSites,
                                    const std::vector<uint32_t>& clusterSites = {}) noexcept;

}  // namespace rawrcam::develop

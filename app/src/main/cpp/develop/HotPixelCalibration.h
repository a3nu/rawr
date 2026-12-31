#pragma once

#include "develop/BayerDefectCorrection.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rawrcam::develop::calibration {
// Explicit dark-frame measurements only. No normal-capture learning.
inline constexpr uint32_t kMaxPixels = 56'000'000;
inline constexpr std::size_t kMaxSites = 50'000;
inline constexpr std::size_t kMaxMaps = 32;
inline constexpr std::size_t kMaxBundleBytes = 8 * 1024 * 1024;
inline constexpr std::size_t kMaxKeyBytes = 16 * 1024;
inline constexpr std::size_t kMinFrames = 4, kMaxFrames = 8;
inline constexpr uint32_t kRequestedFrames = 6;

struct Map {
    std::string key, label;
    uint32_t width = 0, height = 0, iso = 0;
    uint64_t exposureNs = 0;
    std::vector<uint32_t> sites;
};
struct Bundle {
    std::string device;
    std::vector<Map> maps;
};
struct Measurement {
    std::string reason;
    std::size_t scanned = 0, votes = 0;
    std::vector<uint32_t> sites;
};
using ReadFrame = std::function<void(std::size_t, std::vector<uint8_t>&)>;

// Validate the covered-lens signal in distributed regions and require at
// least 75% (and at least four) independent high-sensitivity spatial votes.
// At most one RAW plane in RAM; no journal bytes are ever modified.
Measurement measure(const std::vector<BayerDefectPlane>& planes, const ReadFrame& read) noexcept;
bool validMap(const Map& map) noexcept;
// Coordinate lists frozen into a private capture job must be bounded and
// interior, sorted and unique, independently of the persisted bundle.
bool validSites(uint32_t width, uint32_t height, const std::vector<uint32_t>& sites) noexcept;
// Take an immutable device-validated snapshot at request admission. Missing,
// foreign and damaged bundles fail closed; never consult the store on replay.
std::shared_ptr<const Bundle> captureMaps(const std::string& filesDir, const std::string& device) noexcept;
const Map* findMap(const Bundle& bundle, const Map& route) noexcept;
bool validDevice(const std::string& device) noexcept;
bool encode(const Bundle& bundle, std::vector<uint8_t>& bytes) noexcept;
bool decode(const std::vector<uint8_t>& bytes, const std::string& device, Bundle& bundle) noexcept;

// The user-facing arm lives only in this process and expires. Exactly the
// selected capture nonce can run it; journal replay cannot learn.
bool arm(const std::string& filesDir, const std::string& device, const std::string& nonce,
         const std::string& targetLens) noexcept;
// The JNI acquisition may claim an armed nonce only once, even before measurement starts.
bool claimAcquisition(const std::string& nonce) noexcept;
bool isArmed(const std::string& nonce) noexcept;
bool matchesTargetLens(const std::string& nonce, const std::string& lens) noexcept;
void reject(const std::string& nonce, const std::string& reason) noexcept;
void cancel() noexcept;
std::string status(const std::string& filesDir, const std::string& device);
// UI-only metadata. Matching/repair still uses the entire route key.
struct Summary {
    std::string lens, label;
    uint32_t width, height;
    std::size_t sites;
};
std::vector<Summary> summaries(const std::string& filesDir, const std::string& device);
bool clearLens(const std::string& filesDir, const std::string& device, const std::string& lens) noexcept;
std::string progress(const std::string& nonce);
std::vector<uint8_t> exportBundle(const std::string& filesDir, const std::string& device);
bool importBundle(const std::string& filesDir, const std::string& device, const std::vector<uint8_t>& bytes) noexcept;
bool clearBundle(const std::string& filesDir, const std::string& device) noexcept;
// Called only by the live spooler after the original burst is durable.
void calibrate(const std::string& filesDir, const std::string& nonce, Map map,
               const std::vector<BayerDefectPlane>& planes, const ReadFrame& read) noexcept;
} // namespace rawrcam::develop::calibration

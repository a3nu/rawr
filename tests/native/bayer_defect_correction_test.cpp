#include "develop/BayerDefectCorrection.h"
#include "develop/SingleJpegDefectCorrection.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string_view>
#include <vector>

using namespace rawrcam::develop;

namespace {
uint32_t index(const BayerDefectPlane& p, unsigned x, unsigned y) {
    return y * p.width + x;
}
uint16_t code(const std::vector<uint8_t>& raw, uint32_t i) {
    const auto b = std::size_t(i) * 2u;
    return uint16_t(uint16_t(raw[b]) | (uint16_t(raw[b + 1]) << 8u));
}
void setCode(std::vector<uint8_t>& raw, uint32_t i, uint16_t value) {
    const auto b = std::size_t(i) * 2u;
    raw[b] = uint8_t(value);
    raw[b + 1] = uint8_t(value >> 8u);
}
void setSignal(std::vector<uint8_t>& raw, const BayerDefectPlane& p, unsigned x, unsigned y, float signal) {
    const float black = p.blackByPhase[(x & 1u) + 2u * (y & 1u)];
    setCode(raw, index(p, x, y), uint16_t(std::lround(black + signal * (p.white - black))));
}
BayerDefectPlane plane(unsigned w = 96, unsigned h = 64, float white = 1023.0f) {
    return {w, h, w * 2u, 1u, {64.0f, 96.0f, 80.0f, 112.0f}, white};
}
std::vector<uint8_t> flat(const BayerDefectPlane& p, float signal) {
    std::vector<uint8_t> raw(std::size_t(p.width) * p.height * 2u);
    for (unsigned y = 0; y < p.height; ++y)
        for (unsigned x = 0; x < p.width; ++x) setSignal(raw, p, x, y, signal);
    return raw;
}
BayerDefectOptions options(BayerDefectSensitivity sensitivity = BayerDefectSensitivity::Medium, unsigned workers = 4) {
    BayerDefectOptions o;
    o.sensitivity = sensitivity;
    o.workers = workers;
    return o;
}
void isolatedPairsAndScene() {
    for (const float white : {1023.0f, 4095.0f, 16383.0f, 65535.0f}) {
        const auto p = plane(96, 64, white);
        auto raw = flat(p, .005f);
        setSignal(raw, p, 12, 12, .8f);
        setSignal(raw, p, 30, 12, .65f);
        setSignal(raw, p, 31, 12, .55f);
        // A resolved bright point sprawls across many CFAs and must survive.
        for (unsigned y = 20; y < 23; ++y)
            for (unsigned x = 40; x < 43; ++x) setSignal(raw, p, x, y, .7f);
        // A dead sample in a bright, otherwise uniform region.
        for (unsigned y = 38; y < 49; ++y)
            for (unsigned x = 58; x < 69; ++x) setSignal(raw, p, x, y, .55f);
        setSignal(raw, p, 63, 43, .0f);
        const auto original = raw;
        const auto a = detectBayerDefects(raw, p, options(BayerDefectSensitivity::Medium, 1));
        const auto b = detectBayerDefects(raw, p, options());
        assert(a.status == BayerDefectStatus::Ok && b.status == BayerDefectStatus::Ok);
        const std::vector<uint32_t> expected{
            index(p, 12, 12), index(p, 30, 12), index(p, 31, 12), index(p, 63, 43)};
        assert(a.sites == expected);
        assert(a.sites == b.sites && original == raw);
        const auto repaired = repairBayerDefects(raw, p, a.sites);
        assert(repaired.status == BayerDefectStatus::Ok && repaired.replaced == 4 && repaired.skipped == 0);
        for (uint32_t i = 0; i < p.width * p.height; ++i)
            if (!std::binary_search(expected.begin(), expected.end(), i)) assert(code(raw, i) == code(original, i));
        assert(code(raw, index(p, 12, 12)) == code(raw, index(p, 10, 12)));
        assert(code(raw, index(p, 30, 12)) == code(raw, index(p, 28, 12)));
        assert(code(raw, index(p, 31, 12)) == code(raw, index(p, 33, 12)));
        assert(code(raw, index(p, 63, 43)) == code(raw, index(p, 61, 43)));
    }
}
void sensitivityAndLimits() {
    const auto p = plane();
    auto raw = flat(p, .001f);
    setSignal(raw, p, 12, 12, .023f);
    auto a = detectBayerDefects(raw, p, options(BayerDefectSensitivity::Low));
    auto b = detectBayerDefects(raw, p, options(BayerDefectSensitivity::Medium));
    assert(a.status == BayerDefectStatus::Ok && a.sites.empty());
    assert(b.status == BayerDefectStatus::Ok && b.sites == std::vector<uint32_t>{index(p, 12, 12)});
    assert(detectBayerDefects(raw, p, options(BayerDefectSensitivity::Off)).status == BayerDefectStatus::Disabled);

    for (unsigned x : {20u, 30u, 40u}) setSignal(raw, p, x, 30, .8f);
    auto o = options();
    o.maxSites = 2;
    const auto capped = detectBayerDefects(raw, p, o);
    assert(capped.status == BayerDefectStatus::CandidateLimit && capped.sites.empty());

    auto bad = p;
    bad.cfaBlock = 2;
    assert(detectBayerDefects(raw, bad).status == BayerDefectStatus::UnsupportedCfa);
    bad.cfaBlock = 4;
    assert(detectBayerDefects(raw, bad).status == BayerDefectStatus::UnsupportedCfa);
    bad.cfaBlock = 0;
    assert(detectBayerDefects(raw, bad).status == BayerDefectStatus::UnsupportedCfa);
    bad = p;
    ++bad.rowStrideBytes;
    assert(detectBayerDefects(raw, bad).status == BayerDefectStatus::InvalidInput);
    bad = p;
    bad.white = std::numeric_limits<float>::quiet_NaN();
    assert(detectBayerDefects(raw, bad).status == BayerDefectStatus::InvalidInput);
    bad = p;
    bad.blackByPhase[2] = p.white;
    assert(detectBayerDefects(raw, bad).status == BayerDefectStatus::InvalidInput);
    bad = p;
    bad.blackByPhase[1] = -1.0f;
    assert(detectBayerDefects(raw, bad).status == BayerDefectStatus::InvalidInput);
    raw.pop_back();
    assert(detectBayerDefects(raw, p).status == BayerDefectStatus::InvalidInput);
}
void gradientAndToggles() {
    const auto p = plane();
    auto raw = flat(p, .005f);
    for (unsigned y = 0; y < p.height; ++y)
        for (unsigned x = 0; x < p.width; ++x)
            setSignal(raw, p, x, y, .05f + .7f * float(x) / float(p.width) + .05f * float(y) / float(p.height));
    auto a = detectBayerDefects(raw, p, options(BayerDefectSensitivity::High));
    assert(a.status == BayerDefectStatus::Ok && a.sites.empty());
    setSignal(raw, p, 45, 45, 0.f);
    assert(detectBayerDefects(raw, p, options()).sites == std::vector<uint32_t>{index(p, 45, 45)});
    auto o = options();
    o.detectDead = false;
    assert(detectBayerDefects(raw, p, o).sites.empty());
    raw = flat(p, .005f);
    setSignal(raw, p, 40, 40, .7f);
    setSignal(raw, p, 41, 40, .65f);
    o = options();
    o.detectPairs = false;
    assert(detectBayerDefects(raw, p, o).sites.empty());
    assert(detectBayerDefects(raw, p, options()).sites.size() == 2);
    // One partner's own same-phase ring fails the strict rule: neither
    // member may qualify merely via the asymmetric pair test.
    raw = flat(p, .005f);
    setSignal(raw, p, 40, 40, .12f);
    setSignal(raw, p, 41, 40, .10f);
    setSignal(raw, p, 43, 40, .029f);
    assert(detectBayerDefects(raw, p, options(BayerDefectSensitivity::Low)).sites.empty());
}
void sparseRepair() {
    const auto p = plane();
    const auto clean = flat(p, .10f);
    auto raw = clean;
    // Same-phase remosaic cluster; normal repair cannot sample other mapped defects.
    const std::vector<uint32_t> sites{
        index(p, 40, 40), index(p, 42, 40), index(p, 38, 40), index(p, 40, 42), index(p, 40, 38)};
    for (const uint32_t i : sites) setCode(raw, i, 900);
    auto forward = raw, reverse = raw;
    const auto a = repairBayerDefects(forward, p, sites, {sites[0]});
    const std::vector<uint32_t> backwards(sites.rbegin(), sites.rend());
    const auto b = repairBayerDefects(reverse, p, backwards, {sites[0], sites[0]});
    assert(a.status == BayerDefectStatus::Ok && b.status == BayerDefectStatus::Ok);
    assert(a.replaced == sites.size() && b.replaced == a.replaced);
    assert(forward == reverse && forward == clean);

    // Wrong coordinates must not partially mutate the plane.
    auto invalid = raw;
    const auto c = repairBayerDefects(invalid, p, {sites[0], p.width * p.height});
    assert(c.status == BayerDefectStatus::InvalidInput && invalid == raw);

    // Map coordinates can be at an edge even though dynamic detection skips a 2-pixel border.
    auto edge = clean;
    setCode(edge, 0, 800);
    assert(repairBayerDefects(edge, p, {0}).replaced == 1 && edge == clean);

    // Not enough valid same-phase sites: leave untouched.
    const auto tiny = plane(1, 1);
    auto one = flat(tiny, .5f);
    const auto initial = one;
    const auto d = repairBayerDefects(one, tiny, {0});
    assert(d.status == BayerDefectStatus::Ok && d.replaced == 0 && d.skipped == 1 && one == initial);
}
void benchmark() {
    const auto p = plane(8160, 6120);
    auto raw = flat(p, .005f);
    for (unsigned i = 0; i < 100; ++i) setSignal(raw, p, 20 + i * 30, 20 + i * 30, .6f);
    const auto start = std::chrono::steady_clock::now();
    const auto result = detectBayerDefects(raw, p, options(BayerDefectSensitivity::Medium, 4));
    const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    assert(result.status == BayerDefectStatus::Ok && result.sites.size() == 100);
    std::cout << "Synthetic 49.94 MP / 4 workers: " << elapsed << " ms; " << result.sites.size() << " sites\n";
}
}  // namespace

void singleJpegCopyOnWrite() {
    const auto p = plane();
    auto raw = flat(p, .005f);
    setSignal(raw, p, 12, 12, .8f);
    const auto before = raw;
    std::shared_ptr<std::vector<uint8_t>> copy;
    const auto off = correctSingleJpegDefects(raw, copy, p, BayerDefectSensitivity::Off);
    assert(off.status == BayerDefectStatus::Disabled && !copy && raw == before);
    auto unsupported = p;
    unsupported.cfaBlock = 2;
    assert(correctSingleJpegDefects(raw, copy, unsupported, BayerDefectSensitivity::High).status ==
           BayerDefectStatus::UnsupportedCfa && !copy);
    auto clean = flat(p, .005f);
    const auto none = correctSingleJpegDefects(clean, copy, p, BayerDefectSensitivity::Low);
    assert(none.status == BayerDefectStatus::Ok && none.candidates == 0 && !copy);
    const auto corrected = correctSingleJpegDefects(raw, copy, p, BayerDefectSensitivity::Low);
    assert(corrected.status == BayerDefectStatus::Ok && corrected.replaced == 1 && copy && raw == before);
    assert(*copy == clean);
    // Existing HAL concealment is private and reused rather than copied again.
    copy = std::make_shared<std::vector<uint8_t>>(raw);
    auto* owned = copy.get();
    const auto reused = correctSingleJpegDefects(raw, copy, p, BayerDefectSensitivity::Low);
    assert(reused.replaced == 1 && copy.get() == owned && raw == before && *copy == clean);
    assert(bayerDefectSensitivityFromCode(99u) == BayerDefectSensitivity::Off);
}

int main(int argc, char** argv) {
    singleJpegCopyOnWrite();
    isolatedPairsAndScene();
    sensitivityAndLimits();
    gradientAndToggles();
    sparseRepair();
    if (argc == 2 && std::string_view(argv[1]) == "--benchmark") benchmark();
    std::cout << "Bayer defect correction tests passed\n";
}

#pragma once
#include <atomic>
#include <functional>
#include <string>

// Shared by the Android benchmark APK and the Linux host runner. It drives the
// real FrameSr adapter and Freeze backend on synthetic bursts only.
namespace rawrcam::bench {

struct Options {
    bool full = false;    // add full-size merges to the parity and region stages
    bool cpu = true;      // full preset: one CPU merge to compare output codes and time
    int samples = 3;      // warm samples per case
    const std::atomic<bool>* cancel = nullptr;
    std::function<void(const std::string&)> record;  // one JSON object per call
    std::function<void(const std::string&)> say;     // human readable progress
    std::function<int()> thermal;                    // Android thermal status, or -1
};

// Creates and destroys its own GLES 3.1 context on the calling thread.
// Returns false when the GPU backend is unavailable or a correctness check
// failed. Nothing is ever scored as GPU work unless it ran on the GPU path.
bool run(const Options& options, std::string& summary);

}  // namespace rawrcam::bench

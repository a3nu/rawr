#pragma once

#include <cstdint>
#include <fstream>
#include <limits>
#include <string>

namespace rawrcam::capture::multiframe {

// /proc MemAvailable; 0 when unreadable (callers log it, never gate on 0).
inline std::uint64_t readMemAvailableBytes() {
    std::ifstream in("/proc/meminfo");
    std::string key, unit;
    std::uint64_t kb = 0;
    while (in >> key >> kb >> unit)
        if (key == "MemAvailable:") return kb * 1024u;
    return 0;
}

}  // namespace rawrcam::capture::multiframe

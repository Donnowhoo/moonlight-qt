#pragma once
#include <algorithm>
#include <cstdint>
namespace DesktopMouse {
inline bool allowLocal(bool supported, bool absolute, bool captured, bool focused, bool preferred, bool touch) {
    return supported && absolute && captured && focused && preferred && !touch;
}
inline bool canMerge(unsigned window, unsigned device, unsigned buttons,
                     unsigned nextWindow, unsigned nextDevice, unsigned nextButtons, unsigned count) {
    return !buttons && !nextButtons && window == nextWindow && device == nextDevice && count < 64;
}
inline bool allowMode(bool forced, unsigned buttons, bool gesture) {
    return !forced && buttons == 0 && !gesture;
}
struct Point { int x, y; };
inline Point clampPoint(int x, int y, int w, int h) {
    return {std::clamp(x, 0, w - 1), std::clamp(y, 0, h - 1)};
}
struct Metrics {
    unsigned samples = 0, skipped = 0, errors = 0, overFrame = 0;
    unsigned peak = 0, depth = 0, enqueueUs = 0;
    std::uint64_t total = 0;
    void record(std::uint32_t now, std::uint32_t stamp, unsigned merged, unsigned queued,
                unsigned costUs, bool failed) {
        const unsigned age = stamp && now - stamp < 60000U ? now - stamp : 0U;
        ++samples;
        skipped += merged;
        errors += failed;
        overFrame += age >= 17;
        total += age;
        peak = (std::max)(peak, age);
        depth = (std::max)(depth, queued);
        enqueueUs = (std::max)(enqueueUs, costUs);
    }
};
} // namespace DesktopMouse

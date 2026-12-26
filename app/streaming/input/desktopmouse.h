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
// Merge only consecutive, compatible movement. Do not cross an axis
// reversal, drop a delta, or wrap a signed wire field.
inline bool sameDirection(int a, int b) {
    return !a || !b || ((a < 0) == (b < 0));
}
inline bool fitsDelta(std::int64_t value) {
    return value >= -32768 && value <= 32767;
}
inline bool combineDelta(int x, int y, int dx, int dy) {
    return sameDirection(x, dx) && sameDirection(y, dy) &&
           fitsDelta(std::int64_t(x) + dx) && fitsDelta(std::int64_t(y) + dy);
}
inline short deltaPart(int value) {
    return static_cast<short>(std::clamp(value, -32768, 32767));
}
struct Point { int x, y; };
inline Point clampPoint(int x, int y, int w, int h) {
    return {std::clamp(x, 0, w - 1), std::clamp(y, 0, h - 1)};
}
struct Metrics {
    unsigned samples = 0, skipped = 0, errors = 0, overFrame = 0;
    unsigned peak = 0, depth = 0, enqueueUs = 0;
    unsigned ages[65]{}; // Milliseconds, capped at 64. No event payloads retained.
    unsigned percentile(unsigned percent) const {
        unsigned accumulated = 0;
        for (unsigned i = 0; i <= 64; ++i) {
            accumulated += ages[i];
            if (100ULL * accumulated >= std::uint64_t(percent) * samples) return i;
        }
        return 64;
    }
    std::uint64_t total = 0;
    void record(std::uint32_t now, std::uint32_t stamp, unsigned merged, unsigned queued,
                unsigned costUs, bool failed) {
        const unsigned age = stamp && now - stamp < 60000U ? now - stamp : 0U;
        ++samples;
        ++ages[(std::min)(age, 64U)];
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

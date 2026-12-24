#pragma once

#include <array>
#include <cstdint>

// No SDL, Qt, clock, or network dependencies: callers supply time and an output sink.
namespace DesktopTouch {
constexpr int adjustPercent(int value, int delta, int low = 0, int high = 100) {
    return value + delta < low ? low : (value + delta > high ? high : value + delta);
}

constexpr bool internalPanel(uint32_t technology) {
    // Internal, LVDS, embedded DisplayPort and embedded UDI.
    return technology == 0x80000000u || technology == 6 || technology == 11 || technology == 13;
}

constexpr int promptButton(int x, int y, int width, int height, int gap) {
    if (y < height / 2 || y >= height - gap || x < gap || x >= width - gap) return -1;
    if (x < width / 2 - gap) return 0;
    return x >= width / 2 + gap ? 1 : -1;
}
// WM_TOUCH already owns both touch and pen input on the shortcut window.
// Bit 7 distinguishes touch from pen; the low byte is not part of the signature.
constexpr bool isPointerPromotedMouse(uintptr_t extraInfo) {
    return (extraInfo & 0xFFFFFF00u) == 0xFF515700u;
}

class KeyOwners {
public:
    enum Owner { Physical = 1, Toolbar = 2, Shortcut = 4 };
    // -1 = release, 0 = no wire transition, 1 = press.
    int set(unsigned key, Owner owner, bool down) {
        auto& value = keys.at(key);
        bool before = value != 0;
        if (down) value = static_cast<unsigned char>(value | owner);
        else value = static_cast<unsigned char>(value & ~owner);
        return before == (value != 0) ? 0 : (value ? 1 : -1);
    }
    bool held(unsigned key) const { return keys.at(key) != 0; }
    void clear() { keys.fill(0); }
private:
    std::array<unsigned char, 256> keys{};
};
}

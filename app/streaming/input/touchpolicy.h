#pragma once

#include <array>
#include <cstdint>

// No SDL, Qt, clock, or network dependencies: callers supply time and an output sink.
namespace DesktopTouch {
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

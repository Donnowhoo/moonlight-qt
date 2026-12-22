#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace DesktopTouch {
// Motion in DIPs, time in SDL milliseconds. Collect the two SDL contacts in
// the same sample window. Wheel units are preserved down to sub-pixel motion.
class KineticScroll {
public:
    explicit KineticScroll(int percent) : scale(2.5 * std::clamp(percent, 50, 200) / 100) {}

    bool coasting() const { return gliding; }
    bool active() const { return gliding || pending != 0 || std::abs(units) >= 1; }
    void cancel() {
        tracking = gliding = false;
        pending = speed = units = travel = 0;
    }
    void sample(uint32_t now, double dy, uint32_t elapsed) {
        if (!std::isfinite(dy) || dy == 0) return;
        if (!tracking) {
            cancel();
            tracking = true;
            origin = now - (std::max)(16u, elapsed);
            sent = now - 8;
        }
        else if (uint32_t(now - last) > 90 || dy * (pending != 0 ? pending : speed) < 0) {
            speed = units = pending = travel = 0;
            origin = last;
        }
        last = now;
        pending += dy;
        travel += std::abs(dy);
    }
    void release(uint32_t now) {
        if (!tracking) return;
        integrate();
        tracking = false;
        uint32_t pause = now - last;
        speed *= 1.0 - (std::min)(1.0, (std::max)(0.0, (double(pause) - 20) / 70));
        gliding = travel >= 16 && std::abs(speed) >= 0.22;
        glideStart = frame = now;
    }
    short tick(uint32_t now) {
        if (!active() || uint32_t(now - sent) < 8) return 0;
        if (tracking && uint32_t(last - origin) >= 8) integrate();
        else if (tracking && pending != 0 && uint32_t(now - last) >= 8) integrate();
        if (gliding) {
            uint32_t dt = now - frame;
            if (dt > 100 || uint32_t(now - glideStart) > 900) {
                cancel(); // No catch-up burst after suspension.
                return 0;
            }
            if (dt >= 8) {
                constexpr double tau = 180;
                double decay = std::exp(-double(dt) / tau);
                units += speed * tau * (1 - decay) * scale;
                speed *= decay;
                frame = now;
                if (std::abs(speed) < 0.015) gliding = false;
            }
        }
        short result = short(std::clamp(units, -480.0, 480.0));
        if (result) {
            sent = now;
            units -= std::trunc(units);
        }
        return result;
    }
private:
    void integrate() {
        if (pending == 0) return;
        double dt = (std::max)(8u, uint32_t(last - origin));
        double v = std::clamp(pending / dt, -2.4, 2.4);
        speed = speed == 0 ? v : speed + (v - speed) * (1 - std::exp(-dt / 32));
        double gain = 1 + 0.5 * std::clamp(std::abs(speed) - 0.15, 0.0, 1.5);
        units += pending * scale * gain;
        origin = last;
        pending = 0;
    }
    double scale;
    double pending = 0, speed = 0, units = 0, travel = 0;
    bool tracking = false, gliding = false;
    uint32_t origin = 0, last = 0, sent = 0, glideStart = 0, frame = 0;
};
}

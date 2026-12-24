#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace DesktopTouch {
// Positions in DIPs, velocity in DIPs per second, wheel delta in 1/120 notches.
// Keep input independent of the render cadence. SDL may split a single pair
// sample into two messages with identical timestamps.
class KineticScroll {
public:
    explicit KineticScroll(int percent) : scale(2.5 * std::clamp(percent, 50, 200) / 100) {}
    bool coasting() const { return gliding; }
    bool active() const { return gliding || std::abs(units) >= 1; }
    void cancel() {
        tracking = gliding = false;
        count = 0;
        units = position = 0;
    }
    void sample(uint32_t now, double dy, uint32_t elapsed) {
        if (!std::isfinite(dy) || dy == 0) return;
        if (!tracking) {
            cancel();
            tracking = true;
            sent = now - 8;
            last = now - (std::max)(8u, elapsed);
        }
        // SDL can report the two halves of a stroke at the same timestamp.
        // Apply gain to their combined delta without double counting.
        if (!count || now != last) {
            segment = weightedSegment = 0;
            segmentMs = (std::max)(4u, elapsed);
        }
        segment += dy;
        double weighted = segment * gain(segment / segmentMs);
        units += (weighted - weightedSegment) * scale;
        weightedSegment = weighted;
        // Estimate release speed from raw, unaccelerated positions.
        if (count == 0 || uint32_t(now - last) > 90 || (dy * previous < 0 && std::abs(dy) >= 1)) {
            count = 0;
            append(last);
        }
        if (std::abs(dy) >= 1 || count == 1) previous = dy;
        position += dy;
        append(now);
        last = now;
    }
    void release(uint32_t now) {
        if (!tracking) return;
        tracking = false;
        uint32_t pause = now - last;
        if (pause >= 80 || count < 2) return;
        double v = velocity() * std::clamp((80.0 - pause) / 60.0, 0.0, 1.0);
        if (std::abs(v) < 50) return;
        // Android's spline fling model in density-independent units.
        // The initial slope is 1/0.35. Friction varies stopping distance
        // nonlinearly with speed. There is no fixed timeout or preset distance.
        constexpr double friction = 9.80665 * 39.37 * 160 * 0.84 * 0.015;
        static const double power = 1.0 / (std::log(0.78) / std::log(0.9) - 1.0);
        double seconds = std::pow(0.35 * std::abs(v) / friction, power);
        duration = seconds * 1000;
        distance = 0.35 * v * seconds * gain(v / 1000);
        travelled = 0;
        start = frame = now;
        gliding = true;
    }
    short tick(uint32_t now) {
        if (!active() || uint32_t(now - sent) < 8) return 0;
        if (gliding) {
            if (uint32_t(now - frame) > 100) {
                cancel(); // Discard stale motion after suspension.
                return 0;
            }
            double t = uint32_t(now - start) / duration;
            gliding = t < 1;
            double target = gliding ? distance * progress(t) : distance;
            units += (target - travelled) * scale;
            travelled = target;
            frame = now;
        }
        short result = short(std::clamp(units, -480.0, 480.0));
        if (result) {
            sent = now;
            units -= result;
        }
        return result;
    }
private:
    struct Sample { uint32_t time; double position; };
    std::array<Sample, 32> history{};
    unsigned count = 0, next = 0;
    double scale, units = 0, position = 0, previous = 0;
    double segment = 0, weightedSegment = 0;
    uint32_t segmentMs = 0;
    double duration = 0, distance = 0, travelled = 0;
    bool tracking = false, gliding = false;
    uint32_t last = 0, sent = 0, start = 0, frame = 0;

    // Original response through 500 DIPs/s, half boost at 2000 DIPs/s.
    // The bounded gain affects wheel travel without extending the glide.
    static double gain(double dipPerMs) {
        double excess = (std::max)(0.0, std::abs(dipPerMs) - 0.5);
        return 1 + 0.85 * excess * excess / (2.25 + excess * excess);
    }

    void append(uint32_t time) {
        auto& newest = history[(next + 31) % 32];
        if (count && newest.time == time) {
            newest.position = position;
            return;
        }
        history[next] = {time, position};
        next = (next + 1) % 32;
        if (count < history.size()) ++count;
    }

    // Weighted least squares over the most recent stroke. Treat same-time
    // contacts as one point. Older, slower motion should not mask a flick.
    double velocity() const {
        double w = 0, wt = 0, wy = 0, wtt = 0, wty = 0;
        for (unsigned i = 0; i < count; ++i) {
            const auto& sample = history[(next + 31 - i) % 32];
            double age = uint32_t(last - sample.time);
            if (age > 90) break;
            double weight = 1.0 / (1.0 + age * age / 900);
            double dy = position - sample.position;
            w += weight;
            wt += age * weight;
            wy += dy * weight;
            wtt += age * age * weight;
            wty += age * dy * weight;
        }
        double denominator = w * wtt - wt * wt;
        if (denominator < 1e-6) return 0;
        return std::clamp(1000 * (w * wty - wt * wy) / denominator, -8000.0, 8000.0);
    }
    // Invert the monotone cubic time coordinate for this frame. Integrating
    // absolute distance rather than stepping velocity avoids frame-rate drift.
    static double progress(double time) {
        double u = time;
        for (int i = 0; i < 5; ++i) {
            double u2 = u * u;
            u -= (u * (0.525 + 0.475 * u2) - time) / (0.525 + 1.425 * u2);
        }
        return u * (1.5 - 0.5 * u * u);
    }
};
}

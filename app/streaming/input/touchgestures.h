#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace DesktopTouch {
// SDL reports one finger at a time. Keep arrival order even if IDs are
// reused or assigned in reverse order. Coordinates are client DIPs.
class TouchGestures {
public:
    enum Kind { Tap, PointTo, LeftDown, LeftUp, MiddleDown, MiddleUp, Move,
                Wheel, ScrollEnd, RightClick, Keyboard, Copy, Paste, SelectAll, Undo,
                ConfirmDisconnect, Volume, Brightness, VideoGamma };
    struct Point { double x = 0, y = 0; };
    struct TapSurface {
        int64_t device;
        int width, height, cell;
        bool operator==(const TapSurface& other) const {
            return device == other.device && width == other.width &&
                   height == other.height && cell == other.cell;
        }
    };
    struct Output {
        Kind kind;
        double x = 0, y = 0;
        double dx = 0, dy = 0;
        uint32_t elapsed = 0;
    };

    bool deciding() const { return waiting; }
    void forgetTap() { haveTap = fourArmed = chordPossible = false; }
    template<class Sink> void down(int id, Point p, uint32_t now, Sink sink, int64_t device = 0) {
        if (find(id) || mode == Suppressed || mode == ThreeEnd) return;
        waiting = false;
        if (count == fingers.size()) {
            forgetTap();
            release(sink);
            mode = Suppressed;
            return;
        }
        fingers[count++] = {id, p, p, 0};
        if (count == 1) {
            if (device != chordDevice || uint32_t(now - fourUp) > 350) fourArmed = false;
            chordDevice = device;
            firstDown = now;
            chordPossible = true;
            mode = One;
            cursor = last = p;
            started = now;
        }
        else if (mode == Four || count == 4) {
            release(sink);
            if (mode == Three && threeTap && chordPossible && device == chordDevice &&
                    uint32_t(now - firstDown) <= 150) {
                chordCenter = center();
                for (auto& finger : fingers) finger.rebase();
                control = Undecided;
                lastAngle = rotation = applied = 0;
                mode = Four;
            }
            else mode = Suppressed;
        }
        else if (count == 3) {
            if (mode != Pair || device != chordDevice) chordPossible = false;
            release(sink);
            mode = Three;
            started = now;
            threeTap = true;
            for (unsigned i = 0; i < count; ++i) fingers[i].rebase();
            last = center();
        }
        else if (mode == Held) {
            // The first finger still owns the button. Start a relative stroke
            // anywhere on the glass, without moving or pressing a second time.
            mode = Resume;
            last = p;
        }
        else {
            if (mode != One || device != chordDevice) chordPossible = false;
            candidate = mode == One && uint32_t(now - started) <= 150;
            pending = false;
            fingers[0].rebase();
            last = center();
            mode = Pair;
            started = now;
        }
    }

    template<class Sink> void motion(int id, Point p, uint32_t now, Sink sink) {
        auto f = find(id);
        if (!f) return;
        f->update(p);
        if (f->peak > slop) chordPossible = false;
        switch (mode) {
        case One: case Pointing:
            if (f->peak > slop && distance(last, p) > 0) {
                mode = Pointing;
                sink(Output{PointTo, p.x, p.y, p.x - last.x, p.y - last.y});
                cursor = last = p;
            }
            break;
        case Pair: classify(now, sink); break;
        case Scroll: scroll(now, sink); break;
        case Drag: case Resume:
            if (f == &fingers[1] && (mode == Drag || f->peak > slop)) {
                mode = Drag;
                move(p, sink);
            }
            break;
        case Three:
            if (threeTap && uint32_t(now - started) >= 400) {
                mode = Editing;
                break;
            }
            if (f->peak > slop) threeTap = false;
            if (distance(last, center()) >= threshold) {
                mode = Middle;
                sink(Output{MiddleDown, last.x, last.y});
                move(center(), sink);
            }
            break;
        case Middle: move(center(), sink); break;
        case Four:
            if (count == 4) adjust(sink);
            break;
        case ThreeEnd: if (f->peak > slop) threeTap = false; break;
        default: break;
        }
    }

    template<class Sink> void tick(uint32_t now, Sink sink) {
        if (waiting && uint32_t(now - motionStarted) >= 90) classify(now, sink);
    }

    template<class Sink> void up(int id, Point p, uint32_t now, Sink sink,
                                const TapSurface* direct = nullptr) {
        auto f = find(id);
        if (!f) return;
        waiting = false;
        // A noisy lift can disqualify a tap, never initiate a new stroke.
        if (mode == Editing) {
            edit(sink);
            mode = Suppressed;
        }
        f->update(p);
        if (mode == Four) {
            // Keep the whole chord local until all four have lifted.
            haveTap = false;
            if (f->peak > slop || uint32_t(now - firstDown) > 300) chordPossible = false;
            *f = fingers[--count];
            if (!count) {
                mode = Idle;
                bool confirm = chordPossible && fourArmed && distance(chordCenter, priorCenter) <= 72;
                fourArmed = chordPossible && !confirm;
                priorCenter = chordCenter;
                fourUp = now;
                if (confirm) sink(Output{ConfirmDisconnect, chordCenter.x, chordCenter.y});
            }
            return;
        }
        fourArmed = chordPossible = false;
        const bool tap = mode == One && f->peak <= slop && uint32_t(now - started) <= 250;
        if (!tap || !direct) forgetTap();
        if (tap) {
            // Taps are sent on lift. Keep the first click immediate and only
            // adjust the position of a confirmed second tap, never a stroke.
            Point target = f->start;
            if (direct && haveTap && *direct == tapSurface &&
                uint32_t(now - tapTime) <= 250 && distance(target, tapPoint) <= 16.0) {
                target = tapPoint;
                forgetTap(); // The next tap starts a fresh pair.
            }
            else if (direct) {
                tapSurface = *direct;
                tapPoint = target;
                tapTime = now;
                haveTap = true;
            }
            sink(Output{Tap, target.x, target.y});
        }
        else if (holding()) {
            if (mode == Drag && f == &fingers[1]) move(p, sink);
            if (f == &fingers[0]) {
                release(sink);
                mode = Suppressed;
            }
            else mode = Held;
        }
        else if (mode == Pair) {
            if (f == &fingers[1] && fingers[0].peak <= slop) {
                if (pending) {
                    startStroke(sink);
                    mode = Held;
                }
                else {
                    if (f->peak <= slop) sink(Output{RightClick, cursor.x, cursor.y});
                    fingers[0].rebase();
                    last = fingers[0].point;
                    mode = Pointing;
                }
            }
            else mode = Suppressed;
        }
        else if (mode == Scroll || mode == Middle) {
            if (mode == Scroll) sink(Output{ScrollEnd});
            else {
                move(center(), sink);
                release(sink);
            }
            mode = Suppressed;
        }
        else if (mode == Three || mode == ThreeEnd) {
            if (f->peak > slop) threeTap = false;
            mode = ThreeEnd;
        }
        *f = fingers[--count];
        if (!count) {
            if (mode == ThreeEnd && threeTap && uint32_t(now - started) <= 300)
                sink(Output{Keyboard});
            mode = Idle;
        }
    }

    template<class Sink> void cancel(Sink sink) {
        forgetTap();
        release(sink);
        mode = Idle;
        count = 0;
        waiting = false;
    }

private:
    enum Mode { Idle, One, Pointing, Pair, Scroll, Drag, Held, Resume,
                Three, Middle, Editing, ThreeEnd, Four, Suppressed } mode = Idle;
    static constexpr double slop = 8, threshold = 12;
    static double distance(Point a, Point b) { return std::hypot(a.x - b.x, a.y - b.y); }
    struct Contact {
        int id;
        Point start, point;
        double peak;
        void rebase() { start = point; peak = 0; }
        void update(Point p) { point = p; peak = (std::max)(peak, distance(start, point)); }
        double dx() const { return point.x - start.x; }
        double dy() const { return point.y - start.y; }
        bool vertical() const { return std::abs(dy()) > slop && std::abs(dx()) <= std::abs(dy()) * 1.25; }
    };
    std::array<Contact, 4> fingers{};
    Point chordCenter{}, priorCenter{};
    int64_t chordDevice = 0;
    uint32_t firstDown = 0, fourUp = 0;
    bool chordPossible = false, fourArmed = false;
    enum Control { Undecided, Turn, Vertical, Horizontal } control = Undecided;
    double lastAngle = 0, rotation = 0, applied = 0;
    unsigned count = 0;
    uint32_t started = 0, motionStarted = 0;
    bool candidate = false, pending = false, waiting = false, threeTap = false;
    Point last{}, cursor{}, stroke{};
    TapSurface tapSurface{};
    Point tapPoint{};
    uint32_t tapTime = 0;
    bool haveTap = false;
    Contact* find(int id) {
        for (unsigned i = 0; i < count; ++i) if (fingers[i].id == id) return &fingers[i];
        return nullptr;
    }
    Point center() const {
        Point sum{};
        for (unsigned i = 0; i < count; ++i) {
            sum.x += fingers[i].point.x;
            sum.y += fingers[i].point.y;
        }
        return {sum.x / count, sum.y / count};
    }
    // Estimate rotation around the moving centroid. SDL delivers four separate
    // updates, so reject partial translations and non-rigid shapes before locking.
    template<class Sink> void adjust(Sink sink) {
        const Point c = center();
        const double dx = c.x - chordCenter.x, dy = c.y - chordCenter.y;
        double dot = 0, cross = 0, radius2 = 0, current2 = 0;
        int moving = 0;
        for (const auto& f : fingers) {
            double x = f.start.x - chordCenter.x, y = f.start.y - chordCenter.y;
            double u = f.point.x - c.x, v = f.point.y - c.y;
            dot += x * u + y * v;
            cross += x * v - y * u;
            radius2 += x * x + y * y;
            current2 += u * u + v * v;
            if (std::hypot(f.dx(), f.dy()) > slop) ++moving;
        }
        if (radius2 < 4 * 18 * 18 || !std::isfinite(current2)) return;
        const double fit = std::hypot(dot, cross);
        const double angle = std::atan2(cross, dot);
        const double degrees = 180.0 / 3.141592653589793;
        if (control == Undecided) {
            if (moving < 3 || fit < 0.7 * radius2 || fit > 1.3 * radius2) return;
            const double error = std::sqrt((std::max)(0.0, (radius2 + current2 - 2 * fit) / 4));
            const double arc = std::abs(angle) * std::sqrt(radius2 / 4);
            if (std::abs(angle) * degrees >= 10 && arc >= 1.15 * std::hypot(dx, dy) &&
                    error < 0.7 * arc) {
                control = Turn;
            }
            else {
                bool vertical = std::abs(dy) > std::abs(dx);
                double major = vertical ? dy : dx;
                if (std::abs(major) < 22 || std::abs(major) < 1.5 * std::abs(vertical ? dx : dy) ||
                    arc > std::abs(major) * 0.6 || error > std::abs(major) * 0.55) return;
                for (const auto& f : fingers)
                    if ((vertical ? f.dy() : f.dx()) * (major < 0 ? -1 : 1) < 9) return;
                control = vertical ? Vertical : Horizontal;
            }
            fourArmed = chordPossible = false;
        }
        // A gesture keeps its axis until the first lift. Preserve sub-step
        // motion and let the user reverse direction without lifting.
        double value = (control == Vertical ? -dy : dx) / 22;
        if (control == Turn) {
            if (fit < 0.5 * radius2) return;
            rotation += std::remainder((angle - lastAngle) * degrees, 360.0);
            lastAngle = angle;
            value = rotation / 6;
        }
        if (!std::isfinite(value)) return;
        const double steps = std::trunc(value - applied);
        if (!steps) return;
        applied += steps;
        sink(Output{control == Turn ? Volume : (control == Vertical ? Brightness : VideoGamma),
                    c.x, c.y, std::clamp(steps, -20.0, 20.0)});
    }
    bool holding() const { return mode == Drag || mode == Held || mode == Resume; }
    template<class Sink> void release(Sink sink) {
        if (holding()) sink(Output{LeftUp});
        else if (mode == Middle) sink(Output{MiddleUp});
    }
    template<class Sink> void move(Point p, Sink sink) {
        if (p.x != last.x || p.y != last.y) sink(Output{Move, p.x - last.x, p.y - last.y});
        last = p;
    }
    template<class Sink> void startStroke(Sink sink) {
        mode = Drag;
        last = fingers[1].start;
        sink(Output{LeftDown, cursor.x, cursor.y});
        move(stroke, sink);
    }
    template<class Sink> void scroll(uint32_t now, Sink sink) {
        double y = center().y;
        if (y != last.y) {
            sink(Output{Wheel, 0, y - last.y, 0, 0, uint32_t(now - started)});
            last.y = y;
            started = now;
        }
    }
    template<class Sink> void classify(uint32_t now, Sink sink) {
        const auto& a = fingers[0];
        const auto& b = fingers[1];
        pending = a.peak < threshold && b.peak >= threshold;
        stroke = b.point;
        if (pending && std::abs(b.dx()) > std::abs(b.dy()) * 1.25) candidate = false;
        if (candidate) {
            if (!waiting && (a.peak > slop || b.peak > slop)) {
                waiting = true;
                motionStarted = now;
            }
            uint32_t elapsed = now - motionStarted;
            if (waiting && elapsed <= 90 && a.vertical() && b.vertical() && a.dy() * b.dy() > 0) {
                waiting = false;
                mode = Scroll;
                scroll(now, sink);
                return;
            }
            if (!waiting || elapsed < 90) return;
            candidate = false;
        }
        waiting = false;
        if (pending) startStroke(sink);
    }
    template<class Sink> void edit(Sink sink) const {
        // Commit on lift, only if all three moved together along a clear axis.
        Point c = center();
        double x = c.x - last.x, y = c.y - last.y;
        bool horizontal = std::abs(x) > std::abs(y);
        double major = horizontal ? x : y;
        if (std::abs(major) < 48 || std::abs(major) < 1.5 * std::abs(horizontal ? y : x)) return;
        for (unsigned i = 0; i < count; ++i) {
            const auto& f = fingers[i];
            if ((horizontal ? f.dx() : f.dy()) * (major < 0 ? -1 : 1) < 24) return;
        }
        sink(Output{horizontal ? (x < 0 ? Copy : Paste) : (y < 0 ? SelectAll : Undo)});
    }
};
}

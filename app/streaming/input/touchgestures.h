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
                Wheel, ScrollEnd, RightClick, Keyboard, Copy, Paste, SelectAll, Undo };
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
    void forgetTap() { haveTap = false; }
    template<class Sink> void down(int id, Point p, uint32_t now, Sink sink) {
        if (find(id) || mode == Suppressed || mode == ThreeEnd) return;
        waiting = false;
        if (count == fingers.size()) {
            release(sink);
            mode = Suppressed;
            return;
        }
        fingers[count++] = {id, p, p, 0};
        if (count == 1) {
            mode = One;
            cursor = last = p;
            started = now;
        }
        else if (count == 3) {
            release(sink);
            mode = Three;
            started = now;
            threeTap = true;
            for (auto& f : fingers) f.rebase();
            last = center();
        }
        else if (mode == Held) {
            // The first finger still owns the button. Start a relative stroke
            // anywhere on the glass, without moving or pressing a second time.
            mode = Resume;
            last = p;
        }
        else {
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
                Three, Middle, Editing, ThreeEnd, Suppressed } mode = Idle;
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
    std::array<Contact, 3> fingers{};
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
        for (const auto& f : fingers) {
            if ((horizontal ? f.dx() : f.dy()) * (major < 0 ? -1 : 1) < 24) return;
        }
        sink(Output{horizontal ? (x < 0 ? Copy : Paste) : (y < 0 ? SelectAll : Undo)});
    }
};
}

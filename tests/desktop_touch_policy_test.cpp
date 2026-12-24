#include "../app/streaming/input/touchpolicy.h"
// The full application may include Win32's function-like macros first.
#ifdef _WIN32
#include <windows.h>
#endif
#include "../app/streaming/input/touchgestures.h"
#include <cassert>
#include <iostream>
#include <vector>

#include "../app/streaming/input/kineticscroll.h"
using G = DesktopTouch::TouchGestures;
using K = DesktopTouch::KeyOwners;

struct Trace {
    G g;
    std::vector<G::Output> out;
    auto sink() { return [this](G::Output o) { out.push_back(o); }; }
    void down(int i, double x, double y, uint32_t t) { g.down(i, {x, y}, t, sink()); }
    void move(int i, double x, double y, uint32_t t) { g.motion(i, {x, y}, t, sink()); }
    void up(int i, double x, double y, uint32_t t) { g.up(i, {x, y}, t, sink()); }
    void tick(uint32_t t) { g.tick(t, sink()); }
    void expect(std::initializer_list<G::Kind> events) {
        assert(out.size() == events.size());
        size_t i = 0;
        for (auto kind : events) assert(out[i++].kind == kind);
    }
    void pair(uint32_t time = 10) { down(9, 0, 0, 0); down(2, 100, 0, time); }
    void triple() { pair(); down(3, 200, 0, 20); }
};

int levelTests()
{
    using namespace DesktopTouch;
    int tests = 0;
    for (auto kind : {LevelKind::Volume, LevelKind::Brightness, LevelKind::Gamma}) {
        auto scale = levelScale(kind);
        assert(scale.fraction(scale.low - 10) == 0 && scale.fraction(scale.low) == 0);
        assert(scale.fraction(scale.high) == 1 && scale.fraction(scale.high + 10) == 1);
        assert(scale.fraction((scale.low + scale.high) / 2) == 0.5);
        ++tests;
    }
    assert(levelScale(LevelKind::Gamma).fraction(100) == 1.0 / 3);
    ++tests;
    for (auto method : {BrightnessCall::NoOutput, BrightnessCall::Success}) {
        for (int lag : {0, 1, 2}) {
            int writes = 0, reads = 0;
            auto result = setAndVerifyBrightness(20, 5,
                [&](int target) { assert(target == 25); ++writes; return method; },
                [&](int attempt) { assert(reads++ == attempt); return attempt < lag ? 20 : 25; });
            assert(result.state == BrightnessState::Verified && result.value == 25);
            assert(writes == 1 && reads == lag + 1);
            ++tests;
        }
    }
    for (int atLimit : {0, 100}) {
        auto result = setAndVerifyBrightness(atLimit, atLimit == 0 ? -5 : 5,
            [](int) { assert(false); return BrightnessCall::Failed; },
            [](int) { assert(false); return -1; });
        assert(result.state == BrightnessState::Verified && result.value == atLimit);
        ++tests;
    }
    for (int observed : {-1, 105, 70, 62}) {
        int writes = 0, reads = 0;
        auto result = setAndVerifyBrightness(70, -10,
            [&](int target) { assert(target == 60); ++writes; return BrightnessCall::NoOutput; },
            [&](int) { ++reads; return observed; });
        if (observed < 0 || observed > 100) {
            assert(result.state == BrightnessState::Unconfirmed && result.value == -1 && reads == 1);
        }
        else {
            assert(result.state == (observed == 70 ? BrightnessState::Unchanged : BrightnessState::Adjusted));
            assert(result.value == observed && reads == 3);
        }
        assert(writes == 1);
        ++tests;
    }
    auto failed = setAndVerifyBrightness(95, 10,
        [](int target) { assert(target == 100); return BrightnessCall::Failed; },
        [](int) { assert(false); return -1; });
    assert(failed.value == -1 && failed.state == BrightnessState::Failed);
    return tests + 1;
}

int fourTests()
{
    int tests = 0;
    const G::Point start[] = {{150,100},{100,150},{50,100},{100,50}};
    auto press = [&](Trace& a, uint32_t t, double shift = 0, uint32_t span = 75, int device = 0) {
        for (int i = 0; i < 4; ++i)
            a.g.down(i, {start[i].x + shift, start[i].y}, t + span * i / 3, a.sink(), device);
    };
    auto lift = [&](Trace& a, uint32_t t, double shift = 0) {
        for (int i : {3, 1, 0, 2}) a.up(i, start[i].x + shift + 4, start[i].y - 3, t++);
    };
    {
        Trace a;
        press(a, UINT32_MAX - 160, 0, 150); lift(a, UINT32_MAX - 5); a.expect({});
        press(a, 34, 12); a.move(3, 113, 48, 130);
        a.up(0, 162, 100, 148); a.up(3, 112, 50, 158); a.up(1, 112, 150, 159); a.expect({});
        a.up(2, 62, 100, 175); a.expect({G::ConfirmDisconnect});
        press(a, 225); lift(a, 410); a.expect({G::ConfirmDisconnect}); ++tests;
    }
    for (int n = 0; n < 10; ++n) {
        Trace a;
        press(a, 0); lift(a, 100);
        if (n == 0) a.g.cancel(a.sink());
        if (n == 1) a.g.forgetTap();
        const uint32_t t = n == 2 ? 454 : 180;
        press(a, t, n == 3 ? 73 : 0, n == 4 ? 151 : 72, n == 5 ? 1 : 0);
        if (n == 6) a.move(2, 50, 109, t + 90);
        if (n == 7) { a.down(4, 5, 5, t + 88); a.up(4, 5, 5, t + 99); }
        if (n == 8) { a.up(0, 150, 100, t + 88); a.down(0, 150, 100, t + 99); }
        lift(a, t + (n == 9 ? 298 : 180), n == 3 ? 73 : 0);
        a.expect({}); ++tests;
    }
    for (int sign : {-1, 1}) {
        for (G::Kind kind : {G::Volume, G::Brightness, G::VideoGamma}) {
            Trace a;
            press(a, 0);
            for (int j = 1; j <= 12; ++j) {
                for (int i : {1, 3, 2, 0}) {
                    double theta = kind == G::Volume ? sign * j * 0.06 : 0;
                    double x = start[i].x - 100, y = start[i].y - 100;
                    a.move(i, 100 + x * std::cos(theta) - y * std::sin(theta) + (kind == G::VideoGamma ? sign*j*8 : 0),
                           100 + y * std::cos(theta) + x * std::sin(theta) - (kind == G::Brightness ? sign*j*8 : 0),
                           80 + j * 20);
                }
            }
            double sum = 0;
            for (auto o : a.out) {
                assert(o.kind == kind && o.dx * sign > 0);
                sum += o.dx;
            }
            assert(sum * sign == (kind == G::Volume ? 6 : 4));
            a.out.clear();
            a.up(0, 100, 100, 341);
            for (int i : {1, 2, 3}) a.move(i, 500, 600, 343);
            lift(a, 350);
            press(a, 450); lift(a, 560); a.expect({}); ++tests;
        }
    }
    for (int n = 0; n < 3; ++n) {
        Trace a; press(a, 0);
        for (int i = 0; i < 4; ++i) {
            if (n == 0) a.move(i, start[i].x + 60, start[i].y + 60, 110);
            if (n == 1) a.move(i, 100 + (start[i].x - 100) * 1.6, 100 + (start[i].y - 100) * 1.6, 110);
            if (n == 2 && !i) a.move(i, 200, 150, 120);
        }
        lift(a, 145); a.expect({}); ++tests;
    }
    {
        Trace a; press(a, 0);
        for (int i = 0; i < 4; ++i) a.move(i, start[i].x, start[i].y - 47, 120);
        for (int i = 0; i < 4; ++i) a.move(i, start[i].x + 90, start[i].y + 50, 250);
        assert(a.out.front().dx > 0 && a.out.back().dx < 0);
        for (auto o : a.out) assert(o.kind == G::Brightness);
        a.g.cancel(a.sink()); ++tests;
    }
    using namespace DesktopTouch;
    assert(promptButton(60, 80, 336, 112, 7) == 0);
    assert(promptButton(222, 80, 336, 112, 7) == 1);
    for (int x : {0, 166, 168, 171, 330}) assert(promptButton(x, 81, 336, 112, 7) == -1);
    for (int y : {0, 31, 55, 105, 110}) assert(promptButton(244, y, 336, 112, 7) == -1);
    ++tests;
    assert(internalPanel(0x80000000u) && internalPanel(11));
    for (unsigned tech : {0u, 5u, 10u, 12u, 15u, 0xffffffffu}) assert(!internalPanel(tech));
    ++tests;
    assert(adjustPercent(97, 8) == 100 && adjustPercent(3, -5) == 0);
    assert(adjustPercent(175, 10, 60, 180) == 180 && adjustPercent(62, -5, 60, 180) == 60);
    return tests + 1;
}

int gestureTests()
{
    int tests = 0;
    {
        Trace a;
        a.down(1, 0, 0, 0); a.up(1, 8, 0, 250);
        a.down(1, 0, 0, 300); a.up(1, 0, 0, 551);
        a.down(1, 0, 0, 600); a.move(1, 4, 7, 630); a.up(1, 0, 0, 650);
        a.expect({G::Tap, G::PointTo}); ++tests;
    }
    for (bool reverse : {false, true}) {
        int anchor = reverse ? 30 : 1;
        Trace a;
        a.down(anchor, 0, 0, 0); a.move(anchor, 40, 0, 20);
        a.down(2, 100, 0, 40);
        for (int i = 0; i < 20; ++i) a.move(2, 100 + i % 5, 2, 41 + i);
        a.up(2, 103, 2, 80);
        a.expect({G::PointTo, G::RightClick}); assert(a.out.back().x == 40);
        a.down(7, 150, 5, 82); a.move(7, 150, 25, 90);
        a.expect({G::PointTo, G::RightClick, G::LeftDown, G::Move});
        assert(a.out[2].x == 40 && a.out[3].y == 20);
        a.up(7, 150, 25, 91); a.move(anchor, 41, 1, 130); a.tick(10000);
        a.down(5, 900, 500, 10001); a.move(5, 904, 501, 10010); a.up(5, 904, 501, 10012);
        a.down(8, 5, 400, 10020); a.move(8, 20, 405, 10031);
        assert(a.out.back().x == 15 && a.out.back().y == 5);
        a.up(anchor, 41, 1, 10040); a.move(8, 20, 480, 10050); a.up(8, 20, 480, 10060);
        a.expect({G::PointTo, G::RightClick, G::LeftDown, G::Move, G::Move, G::LeftUp}); ++tests;
    }
    {
        Trace a;
        a.pair(); a.up(9, 0, 0, 20); a.up(2, 100, 0, 30); a.expect({}); ++tests;
        a.pair(); a.move(2, 106, 6, 20); a.move(2, 100, 0, 22); a.up(2, 100, 0, 23);
        a.down(4, 50, 20, 24); a.up(4, 50, 100, 25); a.expect({}); ++tests;
        a.down(5, 50, 20, 30); a.up(5, 51, 22, 31); a.up(9, 0, 0, 32);
        a.expect({G::RightClick}); ++tests;
    }
    {
        Trace a;
        a.pair(3000); a.tick(4300); a.up(2, 100, 0, 4301); a.up(9, 0, 0, 4320);
        a.expect({G::RightClick}); ++tests;
        a.pair(); a.move(2, 100, 14, 30); a.up(2, 100, 80, 31);
        a.g.cancel(a.sink()); a.g.cancel(a.sink());
        a.expect({G::RightClick, G::LeftDown, G::Move, G::LeftUp});
        assert(a.out[2].y == 14); ++tests;
    }
    for (int sign : {-1, 1}) {
        Trace a;
        a.pair(150); a.tick(1000); a.move(2, 100, sign * 18, 1100);
        a.tick(1189); a.expect({}); a.move(9, 0, sign * 12, 1190);
        a.move(9, 0, sign * 12.2, 1192);
        a.up(2, 100, sign * 28, 1195); a.move(9, 0, 155, 1198); a.up(9, 0, 155, 1200);
        a.expect({G::Wheel, G::Wheel, G::ScrollEnd});
        assert(a.out[0].y == sign * 15 && std::abs(a.out[1].y - sign * 0.1) < 1e-6); ++tests;
    }
    {
        Trace a;
        a.pair(151); a.move(9, 0, 24, 180); a.move(2, 100, 24, 181);
        a.up(9, 0, 24, 200); a.up(2, 100, 24, 210); a.expect({}); ++tests;
        a.pair(); a.move(9, 0, 24, 20); a.move(2, 100, -24, 22); a.tick(200);
        a.up(2, 100, 0, 300); a.up(9, 0, 0, 301); a.expect({}); ++tests;
        a.pair(); a.move(2, 100, 18, 50); a.g.cancel(a.sink()); a.tick(300); a.expect({}); ++tests;
        a.down(9, 0, 0, UINT32_MAX-90); a.down(2, 100, 0, UINT32_MAX-60);
        a.move(2, 100, 12, UINT32_MAX-50); a.tick(38); a.expect({}); a.tick(39);
        a.up(2, 100, 12, 40); a.up(9, 0, 0, 50);
        a.expect({G::LeftDown, G::Move, G::LeftUp}); ++tests;
    }
    for (int phase = 0; phase < 4; ++phase) {
        Trace a;
        a.pair(); a.move(2, 120, 0, 12);
        if (phase > 0) a.up(2, 120, 0, 13);
        if (phase > 1) a.down(3, 520, 10, 20);
        if (phase > 2) a.move(3, 521, 20, 25);
        a.g.cancel(a.sink()); a.g.cancel(a.sink()); a.tick(5000);
        if (phase == 3) a.expect({G::LeftDown, G::Move, G::Move, G::LeftUp});
        else a.expect({G::LeftDown, G::Move, G::LeftUp});
        ++tests;
    }
    {
        Trace a;
        a.pair(); a.move(2, 120, 0, 15); a.down(3, 200, 0, 20);
        a.move(9, 0, 40, 45);
        a.expect({G::LeftDown, G::Move, G::LeftUp});
        a.move(2, 120, 5, 50); a.move(2, 120, 8, 55);
        assert(a.out.back().kind == G::Move && a.out.back().y == 1);
        a.up(3, 200, 0, 60); a.g.cancel(a.sink());
        a.expect({G::LeftDown, G::Move, G::LeftUp, G::MiddleDown, G::Move, G::Move, G::MiddleUp}); ++tests;
        a.out.clear(); a.triple(); a.up(9, 0, 0, 30); a.up(2, 100, 0, 40); a.up(3, 200, 0, 50);
        a.expect({G::Keyboard}); ++tests;
        a.out.clear(); a.triple(); a.down(4, 0, 0, 30);
        for (int i : {4, 2, 3, 9}) a.up(i, 0, 0, 100);
        a.expect({}); ++tests;
    }
    for (auto kind : {G::Copy, G::Paste, G::SelectAll, G::Undo}) {
        Trace a;
        a.triple();
        int x = kind == G::Copy ? -60 : kind == G::Paste ? 60 : 0;
        int y = kind == G::SelectAll ? -60 : kind == G::Undo ? 60 : 0;
        a.move(9, x, y, 430); a.move(2, 100 + x, y, 432); a.move(3, 200 + x, y, 434);
        a.expect({}); a.up(3, 200 + x, y, 450); a.up(9, x, y, 470); a.up(2, 100 + x, y, 490);
        a.expect({kind}); ++tests;
    }
    for (int failure = 0; failure < 5; ++failure) {
        Trace a;
        a.triple();
        int x = failure == 1 ? 30 : 75, y = failure == 2 ? 75 : 0;
        a.move(9, x, y, 450); a.move(2, 100 + x, y, 451);
        if (failure != 0) a.move(3, 200 + x, y, 452);
        if (failure == 3) a.g.cancel(a.sink());
        if (failure == 4) a.down(4, 12, 12, 455);
        a.up(9, x, y, 460); a.up(2, 100 + x, y, 470); a.up(3, 200 + x, y, 480);
        a.expect({}); ++tests;
    }
    for (int sign : {-1, 1}) {
        for (int drift = 0; drift <= 8; ++drift) {
            Trace a;
            a.pair(12);
            a.move(9, drift * 0.5, 0, 16);
            for (int i = 1; i <= 3; ++i) a.move(2, 100, sign * i * 8, 12 + 8*i);
            a.expect({G::LeftDown, G::Move});
            assert(a.out[0].x == 0 && a.out[1].y == sign*24);
            a.up(2, 148, 73, 44);
            a.tick(10000);
            assert(!a.g.deciding());
            a.down(7, 700, 540, 10001);
            for (int i = 1; i <= 3; ++i) a.move(7, 700 + sign*i*0.5, 540, 10001 + i*8);
            a.up(9, 0, 0, 10026); a.up(7, 0, 0, 10029);
            a.expect({G::LeftDown, G::Move, G::Move, G::LeftUp});
            assert(a.out[2].x == sign*1.5 && a.out[2].y == 0);
            ++tests;
        }
        Trace b;
        b.pair(203);
        for (int i = 1; i <= 7; ++i) b.move(2, 100 + sign*i*0.5, 0, 203 + i*8);
        b.g.cancel(b.sink());
        b.expect({G::LeftDown, G::Move, G::LeftUp}); ++tests;
        Trace c;
        c.pair(205);
        for (int j = 0; j < 20; ++j) c.move(2, 100 + (j%2 ? 6 : -6), 0, 210 + j*8);
        c.up(2, 100, 0, 400); c.up(9, 0, 0, 403);
        c.expect({G::RightClick}); ++tests;
        Trace d;
        d.triple(); d.move(3, 200, 9, 40); d.move(3, 200, 1, 44);
        d.up(9, 0, 0, 56); d.up(2, 100, 0, 60); d.up(3, 200, 0, 65);
        d.expect({G::Keyboard}); ++tests;
    }
    return tests;
}

int doubleTapTests()
{
    int tests = 0;
    const G::TapSurface panel{42, 2880, 1800, 112};
    auto tap = [](Trace& a, double x, double y, uint32_t t, const G::TapSurface* surface) {
        a.down(7, x, y, t - 40);
        a.move(7, x + 2, y - 2, t - 15);
        a.g.up(7, {x + 1, y + 3}, t, a.sink(), surface);
    };
    for (uint32_t t : {100u, UINT32_MAX - 90}) {
        Trace a;
        tap(a, 100, 200, t, &panel);
        a.expect({G::Tap});
        tap(a, 110, 211, t + 156, &panel);
        a.expect({G::Tap, G::Tap});
        assert(a.out[1].x == 100 && a.out[1].y == 200);
        tap(a, 112, 212, t + 300, &panel);
        assert(a.out[2].x == 112 && a.out[2].y == 212);
        ++tests;
    }
    for (int i = 0; i < 8; ++i) {
        Trace a;
        auto other = panel;
        tap(a, 0, 0, 100, &panel);
        if (i == 1) ++other.device;
        if (i == 2) ++other.width;
        if (i == 3) ++other.height;
        if (i == 4) ++other.cell;
        double y = i == 5 ? 1 : 0;
        tap(a, 16, y, i == 6 ? 351 : 350, i == 7 ? nullptr : &other);
        assert(a.out[1].x == (i == 0 ? 0 : 16));
        assert(a.out[1].y == y);
        ++tests;
    }
    for (int i = 0; i < 7; ++i) {
        Trace a;
        tap(a, 0, 0, 100, i == 0 ? nullptr : &panel);
        if (i == 1) a.g.cancel(a.sink());
        if (i == 2) a.g.forgetTap();
        if (i == 3) {
            a.down(1, 2, 2, 120); a.down(2, 100, 100, 130);
            a.up(2, 100, 100, 150); a.up(1, 2, 2, 155);
            a.expect({G::Tap, G::RightClick});
        }
        if (i == 4) {
            a.down(1, 2, 2, 120); a.move(1, 14, 2, 140);
            a.g.up(1, {14, 2}, 150, a.sink(), &panel);
            a.expect({G::Tap, G::PointTo});
        }
        if (i == 5) {
            a.down(1, 2, 2, 120); a.g.up(1, {14, 2}, 150, a.sink(), &panel);
            a.expect({G::Tap});
        }
        if (i == 6) tap(a, 4, 4, 180, nullptr);
        tap(a, 6, 5, 260, &panel);
        assert(a.out.back().x == 6 && a.out.back().y == 5);
        ++tests;
    }
    return tests;
}

int scrollTests()
{
    using Scroll = DesktopTouch::KineticScroll;
    int tests = 0;
    // A fixed path should accelerate smoothly before release as well as
    // during the glide. Neither the sampling rate nor split fingers add gain.
    for (int sign : {-1, 1}) {
        int prior = 0;
        for (uint32_t ms : {96u,48u,24u,12u,6u}) {
            Scroll s(100);
            s.sample(ms, sign * 24, ms);
            s.sample(ms, sign * 24, 0);
            int delta = sign * s.tick(ms);
            if (ms == 96) assert(delta == 120);
            if (ms == 24) assert(delta == 171);
            assert(delta > prior && delta <= 222);
            prior = delta;
        }
        assert(prior > 210);
        ++tests;
    }
    for (uint32_t interval : {4u,8u,16u,32u}) {
        Scroll s(100);
        int total = 0;
        for (uint32_t t = interval; t <= 160; t += interval) {
            s.sample(t, 2 * interval, interval);
            total += s.tick(t);
        }
        total += s.tick(168);
        assert(std::abs(total - 1140) <= 1);
        ++tests;
    }
    auto fling = [](unsigned dt, double delta, int& duration) {
        Scroll scroll(100);
        int direct = 0;
        for (unsigned i = 1; i <= 6; ++i) {
            scroll.sample(i * dt, delta, dt);
            direct += scroll.tick(i * dt);
        }
        assert(direct >= 6 * delta * 2.5 - 1 && direct <= 6 * delta * 2.5 * 1.85);
        unsigned release = 6 * dt;
        scroll.release(release);
        int tail = 0;
        duration = 0;
        while (scroll.active() && duration < 5000) {
            duration += 8;
            int part = scroll.tick(release + duration);
            assert(part >= 0);
            tail += part;
        }
        assert(!scroll.active());
        return tail;
    };
    int t1, t2, t3;
    int a = fling(32, 40, t1), b = fling(16, 40, t2), c = fling(8, 40, t3);
    assert(t1 < t2 && t2 < t3 && t3 > 1000); ++tests;
    assert(b > 2*a && c > 2*b && c < 4*b); ++tests;
    int prior = 0;
    for (int d = 8; d <= 56; ++d) {
        int amount = fling(8, d, t1);
        assert(amount > prior);
        prior = amount;
    }
    ++tests;
    auto finish = [](bool fastLast) {
        Scroll scroll(100);
        for (unsigned i = 1; i <= 16; ++i) {
            scroll.sample(12*i, (i > 8) == fastLast ? 30 : 2, 12);
            scroll.tick(12*i);
        }
        scroll.release(192);
        int tail = 0;
        for (unsigned t = 200; t < 4000; t += 8) tail += scroll.tick(t);
        return tail;
    };
    assert(finish(true) > 5 * finish(false)); ++tests;
    Scroll stopped(100);
    stopped.sample(16, 60, 16);
    stopped.tick(16);
    stopped.release(120);
    assert(!stopped.coasting()); ++tests;
    Scroll reverse(100);
    reverse.sample(10, 32, 10); reverse.tick(10);
    reverse.sample(22, -16, 12); reverse.tick(22); reverse.release(23);
    assert(reverse.tick(40) < 0); ++tests;
    Scroll slowDrag(100);
    slowDrag.sample(10, 12, 10); slowDrag.tick(10);
    slowDrag.sample(210, 5, 200); slowDrag.tick(210); slowDrag.release(212);
    assert(!slowDrag.coasting()); ++tests;
    auto swipe = [](int sign, unsigned step, int sensitivity, uint32_t time, unsigned pause,
                    unsigned frame, int& tail) {
        Scroll s(sensitivity);
        int total = 0;
        for (int i = 0; i < 12; ++i) {
            time += step;
            s.sample(time, 4 * sign, step);
            s.sample(time, 4 * sign, 0);
            total += s.tick(time);
        }
        time += pause;
        s.release(time);
        total += s.tick(time);
        tail = 0;
        for (unsigned i = 0; i < 150; ++i) {
            time += frame;
            int delta = s.tick(time);
            assert(delta * sign >= 0 && std::abs(delta) <= 480);
            tail += delta;
        }
        assert(!s.active() && s.tick(time + 10000) == 0);
        return total + tail;
    };
    int tail = 0;
    int slow = swipe(1, 64, 100, 0, 0, 16, tail);
    assert(tail >= 0 && slow >= 240 && slow <= 260); ++tests;
    int medium = swipe(1, 24, 100, 0, 0, 16, tail);
    assert(tail > 0 && medium > slow); ++tests;
    int fast = swipe(1, 8, 100, 0, 0, 16, tail);
    assert(fast > medium && tail > 120); ++tests;
    assert(std::abs(swipe(1, 8, 100, UINT32_MAX - 65, 0, 8, tail) - fast) <= 2); ++tests;
    assert(swipe(-1, 8, 100, 0, 0, 16, tail) == -fast); ++tests;
    assert(std::abs(swipe(1, 8, 50, 0, 0, 16, tail) * 2 - fast) <= 2); ++tests;
    assert(std::abs(swipe(1, 8, 200, 0, 0, 16, tail) - fast * 2) <= 2); ++tests;
    assert(swipe(1, 8, 100, 0, 120, 16, tail) < fast && tail == 0); ++tests;
    Scroll s(100);
    s.sample(10, 40, 20); s.release(15); s.tick(16); assert(s.active() && s.coasting());
    s.cancel(); assert(!s.active() && s.tick(40) == 0); ++tests;
    s.sample(50, 20, 10); s.tick(60); s.sample(70, -20, 20); s.release(70);
    assert(s.tick(80) < 0); assert(s.tick(600) == 0 && !s.active()); ++tests;
    int packets = 0;
    for (unsigned i = 0; i < 1000; ++i) {
        s.sample(1000 + i, 0.2, 1);
        if (s.tick(1000 + i)) ++packets;
    }
    assert(packets <= 125 && packets >= 100); ++tests;
    s.cancel();
    int total = 0;
    for (unsigned i = 1; i <= 100; ++i) {
        s.sample(i * 16, 0.04, 16);
        total += s.tick(i * 16);
    }
    assert(total >= 9 && total <= 11); ++tests;
    return tests;
}

int main()
{
    int tests = 0;
    {
        // Windows sets bit 7 for touch. Both promoted sources must be ignored
        // after WM_TOUCH, while real mouse input must still operate the bar.
        for (uintptr_t id = 0; id < 128; ++id) {
            assert(DesktopTouch::isPointerPromotedMouse(0xFF515780u | id));
            assert(DesktopTouch::isPointerPromotedMouse(0xFF515700u | id));
        }
        assert(!DesktopTouch::isPointerPromotedMouse(0));
        assert(!DesktopTouch::isPointerPromotedMouse(0x12345678));
        ++tests;
    }
    // Both acquisition orders, each release order, all toolbar modifier VKs.
    for (unsigned vk : {0xA0, 0xA2, 0xA4}) {
        for (bool physicalFirst : {false, true}) {
            for (bool physicalReleaseFirst : {false, true}) {
                K keys;
                auto first = physicalFirst ? K::Physical : K::Toolbar;
                auto second = physicalFirst ? K::Toolbar : K::Physical;
                assert(keys.set(vk, first, true) == 1);
                assert(keys.set(vk, second, true) == 0);
                assert(keys.set(vk, K::Shortcut, true) == 0);
                assert(keys.set(vk, K::Shortcut, false) == 0);
                assert(keys.set(vk, physicalReleaseFirst ? K::Physical : K::Toolbar, false) == 0);
                assert(keys.set(vk, physicalReleaseFirst ? K::Toolbar : K::Physical, false) == -1);
                assert(keys.set(vk, first, false) == 0);
                assert(!keys.held(vk)); ++tests;
            }
        }
    }
    tests += gestureTests();
    tests += fourTests();
    tests += levelTests();
    tests += doubleTapTests();
    tests += scrollTests();
    std::cout << tests << " desktop touch policy scenarios passed\n";
}

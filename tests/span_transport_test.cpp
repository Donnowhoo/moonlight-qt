#include "../app/streaming/spantransport.h"

#include <cassert>
#include <iostream>
#include <thread>
#include <vector>

int main()
{
    using namespace SpanTransport;
    assert(desktopStartKbps(53000, true, true, false, false) == 45050);
    assert(desktopStartKbps(32000, true, true, false, false) == 30000);
    for (int b : {0, 5000, 30000, 53000, 150000, 1000000}) {
        assert(desktopStartKbps(b, false, true, false, false) == b);
        assert(desktopStartKbps(b, true, false, false, false) == b);
        assert(desktopStartKbps(b, true, true, true, false) == b);
        assert(desktopStartKbps(b, true, true, false, true) == b);
        if (b <= 30000) assert(desktopStartKbps(b, true, true, false, false) == b);
    }
    // A fixed high one-way delay, clock drift, encoding fluctuations, low
    // traffic and a single delayed packet must not request a rate reduction.
    for (unsigned fps : {30u, 60u, 120u, 144u, 240u}) {
        for (int scenario = 0; scenario < 7; ++scenario) {
            DesktopTransit transit;
            unsigned first = 0;
            for (unsigned frame = 0; frame < 6 * fps; ++frame) {
                const auto time = frame * 1000000ULL / fps;
                const unsigned host = 25 + frame % 7;
                const unsigned lag = scenario == 0 ? 110000 :
                        scenario == 1 ? (frame == fps ? 2800 : 0) :
                        scenario == 2 ? static_cast<unsigned>(time / 5000) :
                        static_cast<unsigned>(time / 25);
                const auto arrival = 1000000 + time + lag + host * 100;
                const auto timestamp = 0xffff8000u + frame * 90000u / fps;
                bool advise = transit.frame(timestamp, arrival, host, scenario == 3 ? 1500 : 4500000 / fps,
                                            scenario == 4 ? 0 : 53000, arrival + (scenario == 5 ? 95000 : 2000));
                if (advise && !first) first = frame;
            }
            if (scenario == 6) {
                assert(first && first <= fps && transit.peakUs >= 8000);
            } else assert(!first);
        }
    }
    DesktopTransit transit;
    assert(transit.permit(1000000) && !transit.permit(1799999) && transit.permit(1800000));
    assert(!transit.frame(12345, 500, 0, 1000, 53000, 600));
    assert(!transit.frame(12345, 500, 20, 1000, 53000, 450));
    assert(!transit.frame(12345, 500, 20, 1000, 53000, 600));
    assert(!transit.frame(12344, 1500, 20, 1000, 53000, 1600));
    assert(!transit.frame(12344, 900000, 20, 1000, 53000, 910000));
    assert(!transit.windows && !transit.peakUs);
    std::cout << "PASS arrival trend, rollover, fixed RTT, low load, stalls, old host and manual overrides\n";
    DesktopPressure signal;
    for (unsigned i = 0; i < 1000; ++i) {
        assert(!signal.observe(120, 40, 53000, 1000000));
    }
    // An isolated low RTT must not make a fixed high baseline look loaded.
    assert(!signal.observe(3, 40, 53000, 1000000));
    for (int i = 0; i < 5; ++i) assert(!signal.observe(120, 40, 53000, 1000000));
    for (int i = 0; i < 5; ++i) assert(!signal.observe(30, 0, 53000, 1000000));
    assert(!signal.observe(100, 20, 53000, 1000000));
    assert(!signal.observe(100, 20, 53000, 1000000));
    assert(!signal.observe(100, 2, 53000, 1000000));
    assert(!signal.observe(100, 20, 53000, 1000000));
    assert(!signal.observe(0, 20, 53000, 1000000));
    assert(!signal.observe(50, 15.9, 53000, 1000000));
    assert(!signal.observe(51, 16, 53000, 1000000));
    assert(signal.observe(52, 16, 53000, 1000000));
    assert(!signal.observe(30, 20, 53000, 1000000));
    assert(!signal.observe(90, 20, 53000, 1000000));
    assert(!signal.observe(90, 20, 53000, 1000000));
    assert(!signal.observe(90, 20, 53000, 1800000));
    for (int i = 0; i < 1000; ++i) assert(!signal.observe(90, 40, 53000, 1000000));
    for (int i = 0; i < 1000; ++i) assert(!signal.observe(30 + i % 2 * 120, 40, 0, 1000000));
    DesktopRtt summary;
    for (unsigned i = 0; i < 10; ++i) assert(summary.add(9 - i, i == 0) == (i == 9));
    assert(summary.valid == 9 && summary.offered == 1 && summary.p50 == 5 && summary.p95 == 9);
    for (int i = 0; i < 10; ++i) assert(summary.add(0, false) == (i == 9));
    assert(!summary.valid && !summary.p50 && !summary.p95 && !summary.offered);
    std::cout << "PASS negotiated loaded RTT, warm-up, outlier, gap, idle, manual and periodic stats\n";
    assert(!automaticBudget(true, true) && !automaticBudget(false, false));
    assert(automaticBudget(true, false));
    assert(!*singleRequest(true, false, true));
    assert(!*singleRequest(false, true, true));
    assert(std::strcmp(singleRequest(false, false, true), "&sunshineSinglePacing=auto") == 0);
    assert(std::strcmp(singleRequest(false, false, false), "&sunshineSinglePacing=manual") == 0);
    assert(desktopRenderTarget(0, 0, 0, 60) == 0);
    assert(desktopRenderTarget(2, 2, 16000, 60) == 2);
    assert(desktopRenderTarget(2, 2, 17000, 60) == 1);
    assert(desktopRenderTarget(2, 3, 35000, 0) == 2);
    for (int rate : {30, 60, 90, 120, 144, 240}) {
        for (int backlog = 1; backlog <= 3; ++backlog) {
            for (int target = 0; target <= 2; ++target) {
                assert(desktopRenderTarget(target, backlog, 0, rate) >= 1);
                const auto keep = desktopRenderTarget(target, backlog, 100000, rate);
                assert(keep >= 1 && (backlog == 1 || keep == 1));
            }
        }
    }
    DesktopBacklog q;
    assert(!q.catchUp(100000, 0, 12, false));
    assert(!q.catchUp(33000, 60, 12, false));
    assert(!q.catchUp(60000, 60, 2, false));
    assert(!q.catchUp(60000, 60, 14, true));
    assert(q.catchUp(60000, 60, 5, false));
    assert(q.catchUp(50000, 60, 4, false));
    assert(!q.catchUp(40000, 60, 3, false));
    assert(!q.catchUp(35000, 60, 1, false));
    assert(q.peakWaitUs == 100000 && q.peakPending == 14 && q.skipped == 2);
    for (int fps : {30, 60, 120, 144, 240}) {
        for (int i = 0; i < 10000; ++i) {
            assert(!q.catchUp(1000000 / fps, fps, 0, false));
        }
        for (int pending = 14; pending >= 0; --pending) {
            const bool skip = q.catchUp(95000, fps, pending, false);
            assert(q.consecutive <= 2 && (!skip || pending >= 3));
        }
    }
    std::cout << "PASS desktop pacing requests and bounded recovery on 50000 healthy frames and five bursts\n";
    // 4480x1440 at 144 FPS. Check explicit values even on a slower route.
    assert(selectKbps(60000, 99000, false, 100000) == 60000);
    assert(selectKbps(110000, 99000, false, 100000) == 110000);
    assert(selectKbps(62000, 99000, true, 100000) == 82000);
    assert(selectKbps(110000, 99000, true, 100000) == 82000);
    assert(selectKbps(62000, 99000, true, 1000000) == 99000);
    assert(selectKbps(110000, 99000, true, 1000000) == 110000);
    assert(selectKbps(62000, 99000, true, 0) == 99000);
    assert(selectKbps(30000, 64000, true, 100000) == 64000);
    assert(selectKbps(60000, 99000, true, 10000) == 8200);
    assert(selectKbps(62000, 99000, true, 1000000000) == 99000);
    for (int kbps = 500; kbps <= 500000; kbps += 500) {
        assert(selectKbps(kbps, 99000, false, 100000) == kbps);
        assert(selectKbps(kbps, 99000, true, 100000) <= 82000);
    }

    RepairLog log;
    unsigned kept = 0;
    for (int i = 0; i < 100000; ++i) {
        if (log.keep("Unrecoverable frame %d: %d+%d=%d received < %d needed")) ++kept;
    }
    assert(kept == 12 + 100000 / 1024);
    assert(log.keep("Video decode unit queue overflow"));
    assert(log.keep("Request IDR Frame: Transaction failed: %d"));
    assert(log.keep("FEC recovery returned corrupt packet %d"));
    assert(!log.keep("Waiting for RFI frame"));
    assert(!log.keep("Invalidate reference frame request sent (%d to %d)"));
    assert(log.count() == 100002);
    RepairLog independent;
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) {
        threads.emplace_back([&independent]() {
            for (int j = 0; j < 10000; ++j)
                independent.keep("Sending RFI request for unrecoverable frame %d");
        });
    }
    for (auto& thread : threads) thread.join();
    assert(independent.count() == 40000);
    assert(log.count() == 100002);
    std::cout << "PASS dual transport: 1000 manual/automatic bitrate pairs, "
              << kept << " of 100000 repeated messages retained, four concurrent writers\n";
}

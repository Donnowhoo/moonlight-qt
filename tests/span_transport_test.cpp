#include "../app/streaming/spantransport.h"

#include <cassert>
#include <iostream>
#include <thread>
#include <vector>

int main()
{
    using namespace SpanTransport;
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

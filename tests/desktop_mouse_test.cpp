#include "../app/streaming/input/desktopmouse.h"
#include "../app/streaming/input/modenotice.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace DesktopMouse;
    for (int mask=0; mask<64; ++mask) {
        assert(allowLocal(mask&1, mask&2, mask&4, mask&8, mask&16, mask&32) == (mask==31));
        assert(allowMode(mask&1, unsigned(mask&30), mask&32) == (mask==0));
    }
    for (unsigned i=0; i<100000; ++i) {
        assert(canMerge(1,2,0,1,2,0,i) == (i < 64));
        assert(!canMerge(1,2,1,1,2,0,i));
        assert(!canMerge(1,2,0,1,2,1,i));
        assert(!canMerge(1,2,0,2,2,0,i));
        assert(!canMerge(1,2,0,1,3,0,i));
        const auto p = clampPoint(int(i)-100, 1800-int(i), 2880, 1800);
        assert(p.x>=0 && p.x<2880 && p.y>=0 && p.y<1800);
    }
    assert(combineDelta(1, -1, 32766, -32767));
    assert(!combineDelta(32767, 0, 1, 0));
    assert(!combineDelta(0, -32768, 0, -1));
    assert(!combineDelta(20, 30, -1, 5));
    assert(!combineDelta(-10, 10, -1, -1));
    assert(!combineDelta(1, 0, 2147483647, 0));
    for (int n = -100000; n <= 100000; ++n) {
        int rest = n, delivered = 0;
        while (rest) {
            const auto part = deltaPart(rest);
            assert(part != 0 && sameDirection(n, part));
            delivered += part;
            rest -= part;
        }
        assert(delivered == n);
    }
    Metrics latency;
    for (unsigned i = 1; i <= 100; ++i) latency.record(101, i, 0, 0, 0, false);
    assert(latency.percentile(50) == 50 && latency.percentile(95) == 64);
    Metrics common;
    for (unsigned i = 0; i < 100; ++i) common.record(50, i < 94 ? 48U : 32U, 0, 0, 0, false);
    assert(common.percentile(50) == 2 && common.percentile(95) == 18);
    assert(common.percentile(99) == 18 && common.overFrame == 6);
    Metrics m;
    m.record(5,0xfffffff5U,2,3,5,false);
    m.record(18,1,3,1,2,true);
    m.record(15,30,0,0,0,false);
    assert(m.samples==3 && m.skipped==5 && m.errors==1 && m.depth==3);
    assert(m.overFrame==1 && m.peak==17 && m.enqueueUs==5 && m.total==33);
    std::puts("Desktop pointer policy: OK");
}

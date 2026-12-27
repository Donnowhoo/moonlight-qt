#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

class QHostAddress;

namespace SpanTransport {

// Query the receive rate of the route to this host once, without sending packets.
int ethernetKbps(const QHostAddress& address);

inline bool automaticBudget(bool automatic, bool explicitCli)
{
    return automatic && !explicitCli;
}

// Single-display negotiation is independent of span geometry and input mapping.
inline const char* singleRequest(bool span, bool nvidia, bool automatic)
{
    if (span || nvidia) return "";
    return automatic ? "&sunshineSinglePacing=auto" : "&sunshineSinglePacing=manual";
}

// Sample the last control-channel RTT at video window boundaries. A recent
// second-lowest baseline rejects a single low outlier. Idle and interrupted
// windows never contribute to a consecutive high-load run.
class DesktopPressure
{
public:
    bool observe(unsigned rtt, double videoMbps, int budgetKbps, std::uint64_t intervalUs)
    {
        if (budgetKbps <= 0 || intervalUs < 900000 || intervalUs > 1500000 || !rtt || rtt > 5000) {
            m_Streak = 0;
            if (intervalUs > 1500000 || budgetKbps <= 0) m_Count = m_Next = 0;
            return false;
        }
        unsigned low = 5001, second = 5001;
        for (unsigned i = 0; i < m_Count; ++i) {
            const unsigned v = m_History[i];
            if (v < low) {
                second = low;
                low = v;
            } else if (v < second) {
                second = v;
            }
        }
        const bool loaded = m_Count >= 5 && videoMbps >= budgetKbps * 0.00030 &&
                rtt >= second + (std::max)(20U, second / 2);
        m_History[m_Next] = rtt;
        m_Next = (m_Next + 1) % m_History.size();
        if (m_Count < m_History.size()) ++m_Count;
        m_Streak = loaded ? (std::min)(m_Streak + 1, 3U) : 0;
        return m_Streak == 3;
    }

private:
    std::array<unsigned, 30> m_History{};
    unsigned m_Next = 0, m_Count = 0, m_Streak = 0;
};

// Report every ten windows, including windows with no drops. Never replace
// a missing estimate with a zero-latency observation.
struct DesktopRtt
{
    unsigned windows = 0, valid = 0, offered = 0, p50 = 0, p95 = 0;
    std::array<unsigned, 10> samples{};

    bool add(unsigned rtt, bool queued)
    {
        if (windows == samples.size()) *this = {};
        ++windows;
        if (queued) ++offered;
        if (rtt && rtt <= 5000) samples[valid++] = rtt;
        if (windows != samples.size()) return false;
        if (valid) {
            std::sort(samples.begin(), samples.begin() + valid);
            p50 = samples[(valid - 1) / 2];
            p95 = samples[(valid * 95 + 99) / 100 - 1];
        }
        return true;
    }
};

// After a decoder stall, avoid presenting every stale intermediate image.
// Never discard an encoded reference, a refresh frame, or the tail of a burst.
struct DesktopBacklog
{
    unsigned consecutive = 0;
    unsigned skipped = 0;
    unsigned peakPending = 0;
    std::uint64_t peakWaitUs = 0;

    bool catchUp(std::uint64_t waitUs, int fps, int pending, bool refresh)
    {
        peakWaitUs = (std::max)(peakWaitUs, waitUs);
        if (pending > 0) peakPending = (std::max)(peakPending, static_cast<unsigned>(pending));
        if (refresh || fps <= 0 || pending < 3 || consecutive >= 2 ||
                waitUs < 2000000U / static_cast<unsigned>(fps)) {
            consecutive = 0;
            return false;
        }
        ++consecutive;
        ++skipped;
        return true;
    }
};

// Keep a ready frame when the render queue is continuously occupied.
// Limit stale bursts without adding a delay to a newly decoded frame.
inline int desktopRenderTarget(int normal, int pending, std::uint64_t oldestUs, int fps)
{
    if (fps <= 0 || pending <= 0) return normal;
    if (pending >= 2 && oldestUs >= 1000000U / static_cast<unsigned>(fps)) return 1;
    return (std::max)(1, normal);
}

inline int selectKbps(int requested, int combinedDefault, bool automatic, int linkKbps)
{
    if (!automatic) return requested;

    const int target = (std::max)(requested, combinedDefault);
    // The local Ethernet link is an upper bound, not a WAN speed test.
    // Reserve headroom for short bursts, other traffic and protocol headers.
    if (linkKbps < 1000) return target;
    const int budget = static_cast<int>(static_cast<std::int64_t>(linkKbps) * 82 / 100);
    return (std::min)(target, budget);
}

// Retain early samples and periodic evidence without filling the log before
// the end-of-session stats are written. Never suppress decoder or I/O errors.
class RepairLog
{
public:
    bool keep(const char* format)
    {
        static constexpr const char* prefixes[] = {
            "Unrecoverable frame ", "Sending speculative RFI request ",
            "Sending RFI request for unrecoverable frame ",
            "Invalidate reference frame request sent (",
            "Waiting for RFI frame", "Waiting for IDR frame",
            "Network dropped ", "IDR frame request sent"
        };
        for (const char* prefix : prefixes) {
            if (std::strncmp(format, prefix, std::strlen(prefix)) == 0) {
                const auto count = m_Count.fetch_add(1, std::memory_order_relaxed) + 1;
                return count <= 12 || count % 1024 == 0;
            }
        }
        return true;
    }

    unsigned count() const { return m_Count.load(std::memory_order_relaxed); }

private:
    std::atomic<unsigned> m_Count{0};
};

} // namespace SpanTransport

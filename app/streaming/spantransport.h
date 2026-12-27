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

// Older pointer-aware hosts cannot accept in-session delay feedback. Leave
// space for input and competing traffic on unverified high-rate paths only.
// Never change the saved preference, a manual rate or a verified wired LAN.
inline int desktopStartKbps(int kbps, bool automatic, bool relativeAck, bool pressureAck, bool wiredLan)
{
    if (!automatic || !relativeAck || pressureAck || wiredLan || kbps <= 30000) return kbps;
    return (std::max)(30000, kbps - static_cast<int>(static_cast<std::int64_t>(kbps) * 15 / 100));
}

// Use only differences between clocks. Each corrected arrival measures the
// change in transit time relative to an arbitrary first frame, not absolute
// network delay. RTP wraps naturally. Processing latency is in tenths of ms.
class DesktopTransit
{
public:
    bool frame(std::uint32_t stamp, std::uint64_t receiveUs, unsigned hostTenths,
               unsigned bytes, int budgetKbps, std::uint64_t nowUs)
    {
        if (budgetKbps <= 0 || !receiveUs || receiveUs > nowUs || nowUs - receiveUs > 80000 ||
                hostTenths > 800 || !bytes) {
            reset();
            return false;
        }
        if (!hostTenths) return false; // Duplicated frames have a synthetic timestamp.
        const std::uint32_t ticks = stamp - m_Stamp;
        if (!m_LastUs || receiveUs <= m_LastUs || receiveUs - m_LastUs > 250000 ||
                !ticks || ticks > 22500) {
            reset();
        }
        if (m_LastUs) {
            // Keep 1/9 us units to avoid integrating rounding error at 90 kHz.
            m_Transit += static_cast<std::int64_t>(receiveUs - m_LastUs) * 9 -
                         static_cast<std::int64_t>(ticks) * 100 -
                         (static_cast<int>(hostTenths) - static_cast<int>(m_Host)) * 900;
            m_Ticks += ticks;
        }
        m_LastUs = receiveUs;
        m_Host = hostTenths;
        m_Stamp = stamp;
        if (!m_Samples || m_Transit < m_Low) {
            m_Second = m_Low;
            m_Low = m_Transit;
        } else if (m_Samples == 1 || m_Transit < m_Second) {
            m_Second = m_Transit;
        }
        ++m_Samples;
        m_Bytes += bytes;
        if (m_Ticks < 18000) return false;

        // The second earliest arrival suppresses both isolated stalls and a
        // single premature arrival. Require two rising loaded windows.
        const bool valid = m_Samples >= 5 && m_Ticks <= 27000;
        const bool busy = valid && m_Bytes * 8ULL * 90 * 4 >=
                          static_cast<std::uint64_t>(budgetKbps) * m_Ticks;
        const auto low = m_Second;
        bool signal = false;
        if (valid && m_Count) {
            ++windows;
            const auto floor = *(std::min_element)(m_History.begin(), m_History.begin() + m_Count);
            const auto excess = (std::max)(std::int64_t(0), low - floor) / 9;
            peakUs = (std::max)(peakUs, static_cast<unsigned>((std::min)(excess, std::int64_t(1000000))));
            const bool rising = busy && low >= m_Previous + 9000;
            signal = rising && m_Rising && excess >= 8000;
            m_Rising = rising;
        }
        if (valid) {
            m_Previous = low;
            m_History[m_Next] = low;
            m_Next = (m_Next + 1) % m_History.size();
            if (m_Count < m_History.size()) ++m_Count;
        } else {
            m_Count = m_Next = 0;
            m_Rising = false;
        }
        m_Ticks = m_Samples = 0;
        m_Bytes = 0;
        return signal;
    }

    // Both paths share one budget. Rate-limit attempts even on a busy queue.
    bool permit(std::uint64_t nowUs)
    {
        if (nowUs < m_NextOfferUs) return false;
        m_NextOfferUs = nowUs + 800000;
        return true;
    }

    unsigned windows = 0;
    unsigned peakUs = 0;
    unsigned fastOffers = 0;

private:
    void reset()
    {
        m_LastUs = m_Bytes = 0;
        m_Ticks = m_Samples = m_Count = m_Next = 0;
        m_Transit = 0;
        m_Rising = false;
    }

    std::array<std::int64_t, 30> m_History{};
    std::int64_t m_Transit = 0, m_Low = 0, m_Second = 0, m_Previous = 0;
    std::uint64_t m_LastUs = 0, m_Bytes = 0, m_NextOfferUs = 0;
    std::uint32_t m_Stamp = 0, m_Ticks = 0;
    unsigned m_Host = 0, m_Samples = 0, m_Count = 0, m_Next = 0;
    bool m_Rising = false;
};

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

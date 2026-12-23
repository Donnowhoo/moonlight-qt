#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>

class QHostAddress;

namespace SpanTransport {

// Query the receive rate of the route to this host once, without sending packets.
int ethernetKbps(const QHostAddress& address);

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

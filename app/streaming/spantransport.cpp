#include "spantransport.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#endif

#include <QHostAddress>
#include <limits>

int SpanTransport::ethernetKbps(const QHostAddress& address)
{
#ifdef _WIN32
    SOCKADDR_INET remote{};
    if (address.protocol() == QAbstractSocket::IPv4Protocol) {
        remote.Ipv4.sin_family = AF_INET;
        remote.Ipv4.sin_addr.s_addr = htonl(address.toIPv4Address());
    }
    else if (address.protocol() == QAbstractSocket::IPv6Protocol) {
        remote.Ipv6.sin6_family = AF_INET6;
        const auto ipv6 = address.toIPv6Address();
        std::memcpy(&remote.Ipv6.sin6_addr, ipv6.c, sizeof(ipv6.c));
        remote.Ipv6.sin6_scope_id = address.scopeId().toUInt();
    }
    else {
        return 0;
    }

    DWORD index = 0;
    if (GetBestInterfaceEx(reinterpret_cast<sockaddr*>(&remote), &index) != NO_ERROR) return 0;

    MIB_IF_ROW2 nic{};
    nic.InterfaceIndex = index;
    if (GetIfEntry2(&nic) != NO_ERROR || nic.OperStatus != IfOperStatusUp ||
            nic.Type != IF_TYPE_ETHERNET_CSMACD || !nic.InterfaceAndOperStatusFlags.HardwareInterface ||
            nic.ReceiveLinkSpeed == (std::numeric_limits<ULONG64>::max)()) return 0;

    return static_cast<int>((std::min<ULONG64>)(nic.ReceiveLinkSpeed / 1000, 1000000000ULL));
#else
    Q_UNUSED(address)
    return 0;
#endif
}

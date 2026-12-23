#pragma once

#include "nvaddress.h"
#include <QNetworkInterface>
#include <QHostInfo>
#include <QUdpSocket>
#include <QNetworkProxy>
#include <chrono>
#include <cstdint>

// Foreground polling only. A lookup is useful only after a paired PC responds.
class AddressRefresh
{
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;

    // Only RFC 1918 networks can be candidates for learning an address over the LAN.
    static bool isPrivateV4(const QHostAddress& ip)
    {
        const quint32 n = ip.toIPv4Address();
        return ip.protocol() == QAbstractSocket::IPv4Protocol &&
                ((n >> 24) == 10 || (n >> 20) == 0xac1 || (n >> 16) == 0xc0a8);
    }

    static bool isPublicV4(const QHostAddress& ip)
    {
        const quint32 n = ip.toIPv4Address();
        // Exclude CGNAT, link-local, special-purpose, benchmark and documentation networks.
        const quint32 first = n >> 24, subnet = n >> 8;
        return ip.protocol() == QAbstractSocket::IPv4Protocol && !isPrivateV4(ip) &&
                first > 0 && first < 224 && first != 127 &&
                (n >> 22) != 0x191 && (n >> 16) != 0xa9fe && (n >> 17) != 0x6309 &&
                subnet != 0xc00000 && subnet != 0xc00002 && subnet != 0xc05863 &&
                subnet != 0xc63364 && subnet != 0xcb0071;
    }

    static bool tailIp(const QHostAddress& ip)
    {
        return ip.protocol() == QAbstractSocket::IPv4Protocol &&
                (ip.toIPv4Address() >> 22) == 0x191 && ip.toIPv4Address() != 0x64646464;
    }

    static bool machineName(const QString& host)
    {
        if (host.isEmpty() || host.size() > 63 || host.startsWith('-') || host.endsWith('-')) return false;
        bool hasLetter = false;
        for (const auto ch : host) {
            if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')) hasLetter = true;
            else if (ch != '-' && !(ch >= '0' && ch <= '9')) return false;
        }
        return hasLetter;
    }

    static bool isHostname(const NvAddress& address)
    {
        return !address.isNull() && address.address().contains('.') &&
                QHostAddress(address.address()).isNull();
    }

    static bool sameLan(const QHostAddress& peer, const QHostAddress& source, int prefix)
    {
        return isPrivateV4(peer) && isPrivateV4(source) && peer != source &&
                prefix > 0 && prefix < 32 && peer.isInSubnet(source, prefix);
    }

    // A UDP connect selects a source interface without sending a datagram.
    static QHostAddress route(const QHostAddress& destination)
    {
        QUdpSocket socket;
        socket.setProxy(QNetworkProxy::NoProxy);
        socket.connectToHost(destination, 3478);
        return socket.state() == QAbstractSocket::ConnectedState ? socket.localAddress() : QHostAddress();
    }

    static QHostAddress tailSource()
    {
        for (const auto& nic : QNetworkInterface::allInterfaces()) {
            if (!(nic.flags() & QNetworkInterface::IsUp) ||
                    !nic.humanReadableName().contains("Tailscale", Qt::CaseInsensitive)) continue;
            for (const auto& entry : nic.addressEntries()) {
                if (tailIp(entry.ip())) return entry.ip();
            }
        }
        return {};
    }

    static QHostAddress lanSource(const QHostAddress& peer, const QHostAddress& stun)
    {
        const QHostAddress source = route(peer);
        if (!isPrivateV4(source) || source != route(stun)) return {};
        for (const auto& nic : QNetworkInterface::allInterfaces()) {
            if (!(nic.flags() & QNetworkInterface::IsUp) ||
                    (nic.flags() & QNetworkInterface::IsPointToPoint) ||
                    nic.humanReadableName().contains("VPN", Qt::CaseInsensitive)) continue;
#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
            if (nic.type() != QNetworkInterface::Ethernet && nic.type() != QNetworkInterface::Wifi) continue;
#endif
            for (const auto& entry : nic.addressEntries()) {
                if (source == entry.ip() && sameLan(peer, source, entry.prefixLength())) return source;
            }
        }
        return {};
    }

    // Consume a burst of notifications once, at the next normal polling tick.
    bool beginPoll(std::uint64_t generation)
    {
        if (network == generation) return false;
        network = generation;
        next = {};
        nextRecovery = {};
        return true;
    }

    bool current(std::uint64_t generation) const { return network == generation; }

    bool startRecovery(Time now)
    {
        if (now < nextRecovery) return false;
        nextRecovery = now + std::chrono::seconds(15);
        return true;
    }

    bool due(Time now) const { return now >= next; }

    bool finish(Time now, std::uint64_t generation, const QHostAddress& ip)
    {
        if (!current(generation)) return false;
        const bool accepted = isPublicV4(ip);
        next = now + std::chrono::seconds(accepted ? 300 : 60);
        return accepted;
    }

private:
    std::uint64_t network{};
    Time next{};
    Time nextRecovery{};
};

#include "../app/backend/addressrefresh.h"
#include <QCoreApplication>
#include <cassert>
#include <iostream>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    using A = AddressRefresh;
    auto ip = [](const char* s) { return QHostAddress(QString::fromLatin1(s)); };
    for (const auto bad : {"", "localhost", "0.0.0.0", "10.0.0.1", "127.0.0.1", "169.254.1.1",
            "172.31.1.1", "192.168.0.4", "100.64.0.1", "100.127.255.254", "192.0.2.1", "198.18.1.1",
            "198.51.100.1", "203.0.113.1", "224.0.0.1", "255.255.255.255", "::1"}) {
        assert(!A::isPublicV4(ip(bad)));
    }
    assert(A::sameLan(ip("10.1.4.1"), ip("10.1.4.2"), 24));
    assert(!A::sameLan(ip("10.1.4.1"), ip("10.1.5.2"), 24));
    assert(!A::sameLan(ip("10.1.4.1"), ip("10.1.4.1"), 24));
    assert(!A::sameLan(ip("10.1.4.1"), ip("10.1.4.2"), 0));
    assert(A::machineName("office-2") && !A::machineName("other.example.org"));
    assert(!A::machineName("123") && !A::machineName("-pc"));
    assert(A::tailIp(ip("100.64.0.1")) && A::tailIp(ip("100.127.255.254")));
    assert(!A::tailIp(ip("100.100.100.100")) && !A::tailIp(ip("100.128.0.1")));
    assert(A::isHostname(NvAddress(QStringLiteral("office.example.org"), 47989)));
    assert(!A::isHostname(NvAddress(ip("192.168.2.2"), 47989)));
    A throttle;
    A::Time t{};
    for (int cycle = 0; cycle < 1000; ++cycle) {
        assert(throttle.due(t));
        assert(throttle.finish(t, 0, ip(cycle % 2 ? "8.8.8.8" : "1.1.1.1")));
        for (int i = 1; i < 300; ++i) assert(!throttle.due(t + std::chrono::seconds(i)));
        t += std::chrono::seconds(300);
        assert(throttle.due(t));
        assert(!throttle.finish(t, 0, {}));
        assert(!throttle.due(t + std::chrono::seconds(59)));
        t += std::chrono::seconds(60);
    }
    assert(!throttle.finish(t, 0, ip("100.91.0.1")));
    std::cout << "PASS: public IPv4, direct subnet, MagicDNS, hostname and 1000 refresh/retry cycles" << std::endl;

    A success, failure;
    std::uint64_t network = 0;
    const auto address = ip("1.1.1.1");
    for (int cycle = 0; cycle < 1000; ++cycle) {
        assert(success.finish(t, network, address));
        assert(!failure.finish(t, network, {}));
        assert(success.startRecovery(t));
        assert(!success.startRecovery(t + std::chrono::seconds(14)));
        t += std::chrono::seconds(3);
        assert(!success.beginPoll(network) && !failure.beginPoll(network));
        assert(!success.due(t) && !failure.due(t) && !success.startRecovery(t));

        // A burst of Windows notifications, with a reply still in flight.
        const auto previous = network;
        network += 4;
        assert(!success.current(network));
        assert(!success.finish(t, network, address));
        assert(success.beginPoll(network) && failure.beginPoll(network));
        assert(success.current(network) && !success.current(previous));
        assert(!success.finish(t, previous, address));
        assert(success.due(t) && failure.due(t) && success.startRecovery(t));
        assert(!success.beginPoll(network) && !success.startRecovery(t));
        t += std::chrono::seconds(15);
    }
    std::cout << "PASS: 1000 network changes, stale replies, retry and VPN throttling" << std::endl;
}

#include "networkchangemonitor.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <atomic>

namespace {
// The OS callbacks only invalidate outstanding work. Never touch Qt objects or
// take application locks here, since cancellation waits for callbacks to exit.
std::atomic<std::uint64_t> networkGeneration{0};

void CALLBACK interfaceChanged(PVOID, PMIB_IPINTERFACE_ROW, MIB_NOTIFICATION_TYPE type)
{
    if (type != MibInitialNotification) ++networkGeneration;
}

void CALLBACK addressChanged(PVOID, PMIB_UNICASTIPADDRESS_ROW, MIB_NOTIFICATION_TYPE type)
{
    if (type != MibInitialNotification) ++networkGeneration;
}

void CALLBACK routeChanged(PVOID, PMIB_IPFORWARD_ROW2, MIB_NOTIFICATION_TYPE type)
{
    if (type != MibInitialNotification) ++networkGeneration;
}

void unsubscribe(void*& handle)
{
    if (handle && CancelMibChangeNotify2(handle) == NO_ERROR) handle = nullptr;
}
}
#endif

bool NetworkChangeMonitor::start()
{
#ifdef _WIN32
    if (!m_Interface && NotifyIpInterfaceChange(AF_INET, interfaceChanged, nullptr, FALSE, &m_Interface) != NO_ERROR)
        m_Interface = nullptr;
    if (!m_Address && NotifyUnicastIpAddressChange(AF_INET, addressChanged, nullptr, FALSE, &m_Address) != NO_ERROR)
        m_Address = nullptr;
    if (!m_Route && NotifyRouteChange2(AF_INET, routeChanged, nullptr, FALSE, &m_Route) != NO_ERROR)
        m_Route = nullptr;
    return m_Interface && m_Address && m_Route;
#else
    return true;
#endif
}

void NetworkChangeMonitor::stop()
{
#ifdef _WIN32
    if (m_Interface || m_Address || m_Route) ++networkGeneration;
    unsubscribe(m_Interface);
    unsubscribe(m_Address);
    unsubscribe(m_Route);
#endif
}

std::uint64_t NetworkChangeMonitor::generation()
{
#ifdef _WIN32
    return networkGeneration.load();
#else
    return 0;
#endif
}

#pragma once

#include <cstdint>

// Shared by the foreground pollers. Only the manager starts/stops subscriptions.
class NetworkChangeMonitor
{
public:
    NetworkChangeMonitor() = default;
    NetworkChangeMonitor(const NetworkChangeMonitor&) = delete;
    NetworkChangeMonitor& operator=(const NetworkChangeMonitor&) = delete;
    ~NetworkChangeMonitor() { stop(); }

    bool start();
    void stop();
    static std::uint64_t generation();

private:
#ifdef _WIN32
    void* m_Interface = nullptr;
    void* m_Address = nullptr;
    void* m_Route = nullptr;
#endif
};

#pragma once

#include <QThread>
#include <chrono>
#include <condition_variable>
#include <mutex>

// One worker per host and polling lifetime. A stop also covers the interval
// between a network reply arriving and the worker starting its timed wait.
class ComputerPollingThread : public QThread
{
public:
    void requestStop()
    {
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_Stopped = true;
        }
        m_Wakeup.notify_one();
    }

protected:
    bool stopRequested()
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return m_Stopped;
    }

    bool waitForNextPoll()
    {
        std::unique_lock<std::mutex> lock(m_Mutex);
        return !m_Wakeup.wait_for(lock, std::chrono::seconds(3), [this] { return m_Stopped; });
    }

private:
    std::mutex m_Mutex;
    std::condition_variable m_Wakeup;
    bool m_Stopped = false;
};

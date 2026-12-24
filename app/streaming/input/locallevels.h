#pragma once

#include <atomic>
#include <memory>

// Owned by an individual operation. Never retain a session, controller or
// pointer to the UI in the thread pool.
struct LocalLevelChange {
    static constexpr int Pending = -2;
    std::atomic<int> result{Pending};
    std::atomic<bool> cancelled{false};
    bool volume;

    static std::shared_ptr<LocalLevelChange> start(void* owner, bool volume, int delta);
};

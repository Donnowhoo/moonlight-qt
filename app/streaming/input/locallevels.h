#pragma once

#include <atomic>
#include <memory>
#include "touchpolicy.h"

// Owned by an individual operation. Never retain a session, controller or
// pointer to the UI in the thread pool.
struct LocalLevelChange {
    static constexpr int Pending = -2;
    std::atomic<int> result{Pending};
    std::atomic<bool> cancelled{false};
    bool volume;
    // Written on the worker before publishing result, read after completion.
    const char* stage = "com";
    long status = 0;
    DesktopTouch::BrightnessState state = DesktopTouch::BrightnessState::Failed;

    static std::shared_ptr<LocalLevelChange> start(void* owner, bool volume, int delta);
};

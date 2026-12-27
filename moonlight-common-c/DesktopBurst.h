// The input thread is the only writer. Count already queued messages, never
// sleep or hold a packet waiting for the next one. No changes to ENet flags.
#pragma once

#include <stdbool.h>

#define DESKTOP_BURST_LIMIT 8u

static inline bool desktopFlushDue(unsigned* pending, bool desktopMotion, bool moreData, int result)
{
    if (result < 0 || !moreData) {
        *pending = 0; // Send failure, or the normal ENet service already ran.
        return false;
    }
    if (desktopMotion) {
        if (++*pending < DESKTOP_BURST_LIMIT) return false;
    } else if (*pending == 0) {
        return false;
    }
    // An intervening button, wheel or other input also ends this burst.
    *pending = 0;
    return true;
}

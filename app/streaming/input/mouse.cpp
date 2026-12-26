#include "input.h"

#include <Limelight.h>
#include "SDL_compat.h"
#include "streaming/streamutils.h"

#ifdef Q_OS_WIN32
#include <SDL_syswm.h>
extern "C" int LiDesktopCursor(int local);
extern "C" int LiDesktopRelative(short dx, short dy, int* depth);
extern "C" int LiDesktopPosition(short x, short y, short width, short height, int hover, int* depth, int* merged);

void SdlInputHandler::enableDesktopPointer(bool orderedRelative)
{
    m_DesktopRelative = orderedRelative;
    m_DesktopPointer = m_LocalPreferred = m_AbsoluteMouseMode = true;
    m_PointerLastLog = SDL_GetTicks();
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Desktop pointer v1 negotiated");
}

void SdlInputHandler::pointerNotice(DesktopSuite::Mode mode)
{
    SDL_SysWMinfo info{};
    SDL_VERSION(&info.version);
    if (m_Window && SDL_GetWindowWMInfo(m_Window, &info) && info.subsystem == SDL_SYSWM_WINDOWS) {
        m_ModeNotice.show(mode, info.info.win.window);
    }
}

void SdlInputHandler::showPointerMode()
{
    using DesktopSuite::Mode;
    pointerNotice(!m_AbsoluteMouseMode ? Mode::Relative :
                  (m_MouseCursorCapturedVisibilityState == SDL_ENABLE ? Mode::Absolute : Mode::RemoteOnly));
}

bool SdlInputHandler::pointerModeAvailable()
{
    if (!DesktopMouse::allowMode(m_AbsoluteMouseModeForced, m_PointerButtons | SDL_GetMouseState(nullptr, nullptr),
                                m_DesktopTouch && m_DesktopTouch->ownsPointer())) {
        pointerNotice(m_AbsoluteMouseModeForced ? DesktopSuite::Mode::Locked : DesktopSuite::Mode::Busy);
        return false;
    }
    return true;
}

bool SdlInputHandler::syncLocalCursor(bool captured)
{
    if (!m_DesktopPointer) return false;
    const bool local = DesktopMouse::allowLocal(true, m_AbsoluteMouseMode, captured,
                                                 m_PointerFocused, m_LocalPreferred, m_TouchPointer);
    if (local != m_LocalActive) {
        if (LiDesktopCursor(local) != 0) {
            ++m_PointerStats.errors;
            return false;
        }
        m_LocalActive = local;
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Desktop pointer: local=%d absolute=%d", int(local), int(m_AbsoluteMouseMode));
    }
    m_MouseCursorCapturedVisibilityState = local ? SDL_ENABLE : SDL_DISABLE;
    if (m_AbsoluteMouseMode && captured) {
        SDL_ShowCursor(m_MouseCursorCapturedVisibilityState);
    }
    return true;
}

void SdlInputHandler::releasePointerButtons()
{
    for (int b = BUTTON_LEFT; b <= BUTTON_X2; ++b) {
        if (m_PointerButtons & (1u << b)) {
            if (m_DesktopTouch) m_DesktopTouch->physicalMouse(b, false);
            LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, b);
        }
    }
    m_PointerButtons = 0;
    m_PendingMouseButtonsAllUpOnVideoRegionLeave = false;
    SDL_CaptureMouse(SDL_FALSE);
}

void SdlInputHandler::reportPointer(bool force)
{
    auto& stats = m_PointerStats;
    const auto now = SDL_GetTicks();
    if (!m_DesktopPointer || (!stats.samples && !stats.errors) || (!force && now - m_PointerLastLog < 10000u)) return;
    uint32_t rtt = 0, variance = 0;
    const bool valid = !force && LiGetEstimatedRttInfo(&rtt, &variance);
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Desktop pointer client: samples=%u merged=%u eventAvgMs=%.2f eventMaxMs=%u overFrame=%u "
                "offerMaxUs=%u pendingMax=%u errors=%u rttValid=%d rttMs=%u varianceMs=%u "
                "relative=%d local=%d eventP50Ms=%u eventP95Ms=%u eventP99Ms=%u",
                stats.samples, stats.skipped, double(stats.total) / (std::max)(1u, stats.samples), stats.peak,
                stats.overFrame, stats.enqueueUs, stats.depth, stats.errors, int(valid), rtt, variance,
                int(!m_AbsoluteMouseMode), int(m_LocalActive), stats.percentile(50), stats.percentile(95), stats.percentile(99));
    stats = {};
    m_PointerLastLog = now;
}

bool SdlInputHandler::sendDesktopPoint(int x, int y, int w, int h, bool hover, Uint32 stamp, unsigned skipped)
{
    if (w < 2 || h < 2 || w > 32767 || h > 32767) return false;
    if (m_TouchPointer || (!m_LocalActive && m_LocalPreferred)) {
        m_TouchPointer = false;
        syncLocalCursor(true);
    }
    const auto p = DesktopMouse::clampPoint(x, y, w, h);
    int depth = 0, merged = 0;
    const auto now = SDL_GetTicks();
    const auto begin = LiGetMicroseconds();
    const bool ok = LiDesktopPosition(short(p.x), short(p.y), short(w), short(h), hover, &depth, &merged) == 0;
    m_PointerStats.record(now, stamp, skipped + unsigned(merged), unsigned(depth),
                          unsigned(LiGetMicroseconds() - begin), !ok);
    reportPointer(false);
    return ok;
}

bool SdlInputHandler::sendButtonPoint(int x, int y, Uint32 stamp)
{
    SDL_Rect src{0, 0, m_StreamWidth, m_StreamHeight}, dst{};
    SDL_GetWindowSize(m_Window, &dst.w, &dst.h);
    if (dst.w <= 1 || dst.h <= 1) return false;
    StreamUtils::scaleSourceToDestinationSurface(&src, &dst);
    return sendDesktopPoint(x - dst.x, y - dst.y, dst.w, dst.h, false, stamp, 0);
}
#endif

void SdlInputHandler::notifyMouseLeave()
{
    if (m_NeedsManualCaptureOnLeave) {
        // SDL on Windows doesn't send the mouse button up until the mouse re-enters the window
        // after leaving it. This breaks some of the Aero snap gestures, so we'll capture it to
        // allow us to receive the mouse button up events later.
        //
        // On macOS and X11, capturing the mouse allows us to receive mouse motion outside the
        // window (button up already worked without capture).
        if (m_AbsoluteMouseMode && isCaptureActive()) {
            // NB: Not using SDL_GetGlobalMouseState() because we want our state not the system's
            Uint32 mouseState = SDL_GetMouseState(nullptr, nullptr);
            for (Uint32 button = SDL_BUTTON_LEFT; button <= SDL_BUTTON_X2; button++) {
                if (mouseState & SDL_BUTTON(button)) {
                    SDL_CaptureMouse(SDL_TRUE);
                    break;
                }
            }
        }
    }
}

void SdlInputHandler::handleMouseButtonEvent(SDL_MouseButtonEvent* event)
{
    int button;

    if (event->which == SDL_TOUCH_MOUSEID) {
        // Ignore synthetic mouse events
        return;
    }
    else if (!isCaptureActive()) {
        if (event->button == SDL_BUTTON_LEFT && event->state == SDL_RELEASED &&
                isMouseInVideoRegion(event->x, event->y)) {
            // Capture the mouse again if clicked when unbound.
            // We start capture on left button released instead of
            // pressed to avoid sending an errant mouse button released
            // event to the host when clicking into our window (since
            // the pressed event was consumed by this code).
            setCaptureActive(true);
        }

        // Not capturing
        return;
    }
    else if (m_AbsoluteMouseMode && !isMouseInVideoRegion(event->x, event->y) && event->state == SDL_PRESSED) {
        // Ignore button presses outside the video region, but allow button releases
        return;
    }

    switch (event->button)
    {
        case SDL_BUTTON_LEFT:
            button = BUTTON_LEFT;
            break;
        case SDL_BUTTON_MIDDLE:
            button = BUTTON_MIDDLE;
            break;
        case SDL_BUTTON_RIGHT:
            button = BUTTON_RIGHT;
            break;
        case SDL_BUTTON_X1:
            button = BUTTON_X1;
            break;
        case SDL_BUTTON_X2:
            button = BUTTON_X2;
            break;
        default:
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "Unhandled button event: %d",
                        event->button);
            return;
    }

    if (m_SwapMouseButtons) {
        if (button == BUTTON_RIGHT)
            button = BUTTON_LEFT;
        else if (button == BUTTON_LEFT)
            button = BUTTON_RIGHT;
    }

    // End touch ownership before accepting a physical mouse button. A pending
    // touch timer must never release a physical drag started afterwards.
#ifdef Q_OS_WIN32
    if (m_DesktopPointer) {
        const bool down = event->state == SDL_PRESSED;
        const unsigned bit = 1u << button;
        if (!m_PointerFocused || (!down && !(m_PointerButtons & bit))) return;
        if (m_DesktopTouch) m_DesktopTouch->physicalMouse(button, down);
        // A stationary click after touch is still anchored at the physical pointer.
        // Never omit a release if the last position could not be enqueued.
        if (m_AbsoluteMouseMode && !sendButtonPoint(event->x, event->y, event->timestamp) && down) {
            if (m_DesktopTouch) m_DesktopTouch->physicalMouse(button, false);
            return;
        }
        if (LiSendMouseButtonEvent(down ? BUTTON_ACTION_PRESS : BUTTON_ACTION_RELEASE, button) == 0) {
            if (down) m_PointerButtons |= bit;
            else m_PointerButtons &= ~bit;
        } else {
            ++m_PointerStats.errors;
            if (down && m_DesktopTouch) m_DesktopTouch->physicalMouse(button, false);
        }
        if (!down) finishDesktopTouchClick();
        return;
    }
    if (m_DesktopTouch) m_DesktopTouch->physicalMouse(button, event->state == SDL_PRESSED);
#endif
    LiSendMouseButtonEvent(event->state == SDL_PRESSED ?
                               BUTTON_ACTION_PRESS :
                               BUTTON_ACTION_RELEASE,
                           button);
    if (event->state == SDL_RELEASED) finishDesktopTouchClick();
}

void SdlInputHandler::handleMouseMotionEvent(SDL_MouseMotionEvent* event)
{
    if (!isCaptureActive()) {
        // Not capturing
        return;
    }
    else if (event->which == SDL_TOUCH_MOUSEID) {
        // Ignore synthetic mouse events
        return;
    }

    // Batch all pending mouse motion events to save CPU time
    Sint32 x = event->x, y = event->y, xrel = event->xrel, yrel = event->yrel;
    SDL_Event nextEvent;
#ifdef Q_OS_WIN32
    Uint32 stamp = event->timestamp;
    unsigned skipped = 0;
    if (m_DesktopPointer && !m_PointerFocused) return;
    if (m_DesktopRelative && !m_AbsoluteMouseMode) {
        // The head of the queue is the only possible merge candidate.
        while (!m_PointerButtons && !event->state && skipped < 64 &&
               SDL_PeepEvents(&nextEvent, 1, SDL_PEEKEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT) == 1 &&
               nextEvent.type == SDL_MOUSEMOTION &&
               DesktopMouse::canMerge(event->windowID, event->which, event->state,
                                      nextEvent.motion.windowID, nextEvent.motion.which,
                                      nextEvent.motion.state, skipped) &&
               DesktopMouse::combineDelta(xrel, yrel, nextEvent.motion.xrel, nextEvent.motion.yrel) &&
               SDL_PeepEvents(&nextEvent, 1, SDL_GETEVENT, SDL_MOUSEMOTION, SDL_MOUSEMOTION) == 1) {
            xrel += nextEvent.motion.xrel;
            yrel += nextEvent.motion.yrel;
            ++skipped;
        }
        if (!xrel && !yrel) return;
        const auto now = SDL_GetTicks();
        const auto begin = LiGetMicroseconds();
        int depth = 0;
        bool ok = true;
        while (xrel || yrel) {
            const short dx = DesktopMouse::deltaPart(xrel);
            const short dy = DesktopMouse::deltaPart(yrel);
            if (LiDesktopRelative(dx, dy, &depth) != 0) {
                ok = false;
                break;
            }
            xrel -= dx;
            yrel -= dy;
        }
        m_PointerStats.record(now, stamp, skipped, unsigned(depth), unsigned(LiGetMicroseconds() - begin), !ok);
        reportPointer(false);
        return;
    }
    if (m_DesktopPointer && m_AbsoluteMouseMode) {
        // A filtered GETEVENT would reach past queued clicks, wheels and focus changes.
        // Only collapse a contiguous run of hovers on the same surface and device.
        while (!m_PointerButtons && !event->state && skipped < 64 &&
               SDL_PeepEvents(&nextEvent, 1, SDL_PEEKEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT) == 1 &&
               nextEvent.type == SDL_MOUSEMOTION &&
               DesktopMouse::canMerge(event->windowID, event->which, event->state,
                                      nextEvent.motion.windowID, nextEvent.motion.which,
                                      nextEvent.motion.state, skipped) &&
               SDL_PeepEvents(&nextEvent, 1, SDL_GETEVENT, SDL_MOUSEMOTION, SDL_MOUSEMOTION) == 1) {
            x = nextEvent.motion.x;
            y = nextEvent.motion.y;
            stamp = nextEvent.motion.timestamp;
            ++skipped;
        }
    }
    else
#endif
    while (SDL_PeepEvents(&nextEvent, 1, SDL_GETEVENT, SDL_MOUSEMOTION, SDL_MOUSEMOTION) > 0) {
        event = &nextEvent.motion;

        // Ignore synthetic mouse events
        if (event->which != SDL_TOUCH_MOUSEID) {
            x = event->x;
            y = event->y;
            xrel += event->xrel;
            yrel += event->yrel;
        }
    }

    // We should not reference the original event anymore
    event = nullptr;

    if (m_AbsoluteMouseMode) {
        int windowWidth, windowHeight;
        SDL_GetWindowSize(m_Window, &windowWidth, &windowHeight);
        if (windowWidth < 2 || windowHeight < 2) return;

        SDL_Rect src, dst;
        bool mouseInVideoRegion;

        src.x = src.y = 0;
        src.w = m_StreamWidth;
        src.h = m_StreamHeight;

        dst.x = dst.y = 0;
        dst.w = windowWidth;
        dst.h = windowHeight;

        // Use the stream and window sizes to determine the video region
        StreamUtils::scaleSourceToDestinationSurface(&src, &dst);

        mouseInVideoRegion = isMouseInVideoRegion(x, y, windowWidth, windowHeight);

        // Clamp motion to the video region
        x = qMin(qMax(x - dst.x, 0), dst.w);
        y = qMin(qMax(y - dst.y, 0), dst.h);

        // Send the mouse position update if one of the following is true:
        // a) it is in the video region now
        // b) it just left the video region (to ensure the mouse is clamped to the video boundary)
        // c) a mouse button is still down from before the cursor left the video region (to allow smooth dragging)
        Uint32 buttonState = SDL_GetMouseState(nullptr, nullptr);
        if (buttonState == 0) {
            if (m_PendingMouseButtonsAllUpOnVideoRegionLeave) {
                if (m_NeedsManualCaptureOnLeave) {
                    // Stop capturing the mouse now
                    SDL_CaptureMouse(SDL_FALSE);
                }
                m_PendingMouseButtonsAllUpOnVideoRegionLeave = false;
            }
        }
        if (mouseInVideoRegion || m_MouseWasInVideoRegion || m_PendingMouseButtonsAllUpOnVideoRegionLeave) {
#ifdef Q_OS_WIN32
            if (m_DesktopPointer) {
                sendDesktopPoint(x, y, dst.w, dst.h, !m_PointerButtons && !buttonState, stamp, skipped);
            }
            else
#endif
            LiSendMousePositionEvent((short)x, (short)y, dst.w, dst.h);
        }

        // Adjust the cursor visibility if applicable
        if (mouseInVideoRegion ^ m_MouseWasInVideoRegion) {
            SDL_ShowCursor((mouseInVideoRegion && m_MouseCursorCapturedVisibilityState == SDL_DISABLE) ? SDL_DISABLE : SDL_ENABLE);
            if (!mouseInVideoRegion && buttonState != 0) {
                // If we still have a button pressed on leave, wait for that to come up
                // before we stop sending mouse position events.
                m_PendingMouseButtonsAllUpOnVideoRegionLeave = true;
            }
        }

        m_MouseWasInVideoRegion = mouseInVideoRegion;
    }
    else {
        LiSendMouseMoveEvent(xrel, yrel);
    }
}

void SdlInputHandler::handleMouseWheelEvent(SDL_MouseWheelEvent* event)
{
    if (!isCaptureActive()) {
        // Not capturing
        return;
    }
    else if (event->which == SDL_TOUCH_MOUSEID) {
        // Ignore synthetic mouse events
        return;
    }

#ifdef Q_OS_WIN32
    if (m_DesktopTouch) m_DesktopTouch->cancelGesture("physical-wheel");
#endif
    if (m_AbsoluteMouseMode) {
        int mouseX, mouseY;
        SDL_GetMouseState(&mouseX, &mouseY);
        if (!isMouseInVideoRegion(mouseX, mouseY)) {
            // Ignore scroll events outside the video region
            return;
        }
    }

#if SDL_VERSION_ATLEAST(2, 0, 18)
    if (event->preciseY != 0.0f) {
        // Invert the scroll direction if needed
        if (m_ReverseScrollDirection) {
            event->preciseY = -event->preciseY;
        }

#ifdef Q_OS_DARWIN
        // HACK: Clamp the scroll values on macOS to prevent OS scroll acceleration
        // from generating wild scroll deltas when scrolling quickly.
        event->preciseY = SDL_clamp(event->preciseY, -1.0f, 1.0f);
#endif

        LiSendHighResScrollEvent((short)(event->preciseY * 120)); // WHEEL_DELTA
    }

    if (event->preciseX != 0.0f) {
        // Invert the scroll direction if needed
        if (m_ReverseScrollDirection) {
            event->preciseX = -event->preciseX;
        }

#ifdef Q_OS_DARWIN
        // HACK: Clamp the scroll values on macOS to prevent OS scroll acceleration
        // from generating wild scroll deltas when scrolling quickly.
        event->preciseX = SDL_clamp(event->preciseX, -1.0f, 1.0f);
#endif

        LiSendHighResHScrollEvent((short)(event->preciseX * 120)); // WHEEL_DELTA
    }
#else
    if (event->y != 0) {
        // Invert the scroll direction if needed
        if (m_ReverseScrollDirection) {
            event->y = -event->y;
        }

#ifdef Q_OS_DARWIN
        // See comment above
        event->y = SDL_clamp(event->y, -1, 1);
#endif

        LiSendScrollEvent((signed char)event->y);
    }

    if (event->x != 0) {
        // Invert the scroll direction if needed
        if (m_ReverseScrollDirection) {
            event->x = -event->x;
        }

#ifdef Q_OS_DARWIN
        // See comment above
        event->x = SDL_clamp(event->x, -1, 1);
#endif

        LiSendHScrollEvent((signed char)event->x);
    }
#endif
}

bool SdlInputHandler::isMouseInVideoRegion(int mouseX, int mouseY, int windowWidth, int windowHeight)
{
    SDL_Rect src, dst;

    if (windowWidth < 0 || windowHeight < 0) {
        SDL_GetWindowSize(m_Window, &windowWidth, &windowHeight);
    }

    src.x = src.y = 0;
    src.w = m_StreamWidth;
    src.h = m_StreamHeight;

    dst.x = dst.y = 0;
    dst.w = windowWidth;
    dst.h = windowHeight;

    // Use the stream and window sizes to determine the video region
    StreamUtils::scaleSourceToDestinationSurface(&src, &dst);

    return (mouseX >= dst.x && mouseX <= dst.x + dst.w) &&
           (mouseY >= dst.y && mouseY <= dst.y + dst.h);
}

void SdlInputHandler::updatePointerRegionLock()
{
    // Pointer region lock is irrelevant in relative mouse mode
    if (SDL_GetRelativeMouseMode()) {
        return;
    }

    // Our pointer lock behavior tracks with the fullscreen mode unless the user has
    // toggled it themselves using the keyboard shortcut. If that's the case, they
    // have full control over it and we don't touch it anymore.
    if (!m_PointerRegionLockToggledByUser) {
        // Lock the pointer in true full-screen mode or in any fullscreen mode when only a single monitor is present
        Uint32 fullscreenFlags = SDL_GetWindowFlags(m_Window) & SDL_WINDOW_FULLSCREEN_DESKTOP;
        m_PointerRegionLockActive = (fullscreenFlags == SDL_WINDOW_FULLSCREEN) ||
                                    (fullscreenFlags != 0 && SDL_GetNumVideoDisplays() == 1);
    }

    // If region lock is enabled, grab the cursor so it can't accidentally leave our window.
    if (isCaptureActive() && m_PointerRegionLockActive) {
#if SDL_VERSION_ATLEAST(2, 0, 18)
        SDL_Rect src, dst;

        src.x = src.y = 0;
        src.w = m_StreamWidth;
        src.h = m_StreamHeight;

        dst.x = dst.y = 0;
        SDL_GetWindowSize(m_Window, &dst.w, &dst.h);

        // Use the stream and window sizes to determine the video region
        StreamUtils::scaleSourceToDestinationSurface(&src, &dst);

        // SDL 2.0.18 lets us lock the cursor to a specific region
        SDL_SetWindowMouseRect(m_Window, &dst);
#elif SDL_VERSION_ATLEAST(2, 0, 15)
        // SDL 2.0.15 only lets us lock the cursor to the whole window
        SDL_SetWindowMouseGrab(m_Window, SDL_TRUE);
#else
        SDL_SetWindowGrab(m_Window, SDL_TRUE);
#endif
    }
    else {
        // Allow the cursor to leave the bounds of our video region or window
#if SDL_VERSION_ATLEAST(2, 0, 18)
        SDL_SetWindowMouseRect(m_Window, nullptr);
#elif SDL_VERSION_ATLEAST(2, 0, 15)
        SDL_SetWindowMouseGrab(m_Window, SDL_FALSE);
#else
        SDL_SetWindowGrab(m_Window, SDL_FALSE);
#endif
    }
}

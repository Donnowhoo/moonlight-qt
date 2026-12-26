#pragma once

#include <QtGlobal>
#ifdef Q_OS_WIN32
#include "SDL_compat.h"
#include "touchpolicy.h"
#include "locallevels.h"
#include "kineticscroll.h"
#include <map>
#include "touchgestures.h"
#include "touchdiagnostics.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <array>
#include <set>
#include <utility>
#include <vector>

class SdlInputHandler;

// Created and destroyed on the SDL main thread. The popup never activates Qt.
class DesktopTouchController {
public:
    DesktopTouchController(SdlInputHandler& input, SDL_Window* window, bool toolbar,
                           int scrollPercent, bool absoluteTouch, int width, int height);
    ~DesktopTouchController();
    bool valid() const { return m_Bar != nullptr; }
    bool finger(SDL_TouchFingerEvent* event);
    void observeFinger(SDL_TouchFingerEvent* event, bool direct);
    void tick();
    bool disconnectRequested() const { return m_DisconnectRequested; }
    bool consumePromptInput(const SDL_Event& event);
    void reset();
    void cancelGesture(const char* reason = "action");
    void physicalKey(short key, char action, char modifiers, char flags);
    void physicalMouse(int button, bool down);
    bool ownsPointer() const { return !m_ContactIds.empty() || m_MultiButton || m_PointerActive || m_Confirming; }
    void finishClick() { if (!m_MultiButton) clearOneShot(); }
    int waitMillis() const {
        if (m_Scroll.active() || m_Gestures.deciding()) return 8;
        if (m_Change || m_BrightnessDelta || m_VolumeDelta) return 33;
        return m_Toolbar || m_MultiButton || m_Confirming || m_LevelPopup ? 100 : 1000;
    }
private:
    static void SDLCALL observeWindowsMessage(void*, void*, unsigned int, Uint64, Sint64);
    static LRESULT CALLBACK windowProc(HWND, UINT, WPARAM, LPARAM);
    void pointer(int phase, int x, int y);
    void paint();
    void showLevel(DesktopTouch::LevelKind kind, int value,
                   DesktopTouch::BrightnessState state = DesktopTouch::BrightnessState::Verified);
    void updateLevels(uint32_t now);
    void clearLevels();
    void layout();
    void savePosition();
    void action(int index);
    void key(unsigned key, DesktopTouch::KeyOwners::Owner owner, bool down, char flags = 0);
    char modifiers() const;
    void clearOneShot();
    void position(float x, float y);
    void move(double dx, double dy);
    void multiAction(DesktopTouch::TouchGestures::Output output, uint32_t now);
    bool ready() const;
    int hit(int x, int y) const;
    void logInputDiagnostics(bool force = false);

    SdlInputHandler& m_Input;
    SDL_Window* m_Window;
    HWND m_Owner = nullptr;
    HWND m_Bar = nullptr;
    HWND m_LevelPopup = nullptr;
    POINT m_LevelAnchor{};
    DesktopTouch::LevelKind m_LastLevel = DesktopTouch::LevelKind::Volume;
    unsigned m_LevelLogs = 0;
    const char* m_LastLevelStage = nullptr;
    std::shared_ptr<LocalLevelChange> m_Change;
    int m_BrightnessDelta = 0, m_VolumeDelta = 0;
    uint32_t m_LevelShown = 0, m_LastChange = 0;
    bool m_TouchRegistered = false;
    bool m_Toolbar, m_AbsoluteTouch;
    int m_StreamWidth, m_StreamHeight;
    DesktopTouch::KeyOwners m_Keys;
    std::array<char, 256> m_KeyFlags{};
    std::array<char, 256> m_KeyExtended{};
    std::array<int, 3> m_Modifiers{};
    DesktopTouch::KineticScroll m_Scroll;
    uint32_t m_LastLayout = 0;
    bool m_WasReady = false, m_LayoutDirty = true;
    DesktopTouch::TouchGestures m_Gestures;
    std::map<std::pair<SDL_TouchID, SDL_FingerID>, int> m_ContactIds;
    int m_NextContact = 0, m_MultiButton = 0;
    DesktopTouch::TouchGestures::Point m_MultiPosition{};
    bool m_Blocked = false, m_RightNext = false, m_Braking = false;
    unsigned m_PhysicalButtons = 0;
    bool m_KeyboardFailed = false;
    bool m_Confirming = false, m_DisconnectRequested = false;
    POINT m_PromptAnchor{};
    bool m_Testing = false;
    unsigned m_TestNative = 0, m_TestContacts = 0;
    const wchar_t* m_TestResult = L"";
    float m_RemX = 0, m_RemY = 0;
    bool m_Collapsed = true;
    double m_X = 0.02, m_Y = 0.02;
    int m_Cell = 56, m_Columns = 6, m_Pressed = -1;
    POINT m_DragStart{};
    RECT m_StartRect{};
    bool m_PointerActive = false, m_PointerMoved = false;
    DWORD m_TouchId = 0;
    std::vector<int> m_Actions;
    // Bounded counters only: never record coordinates, typed text or device IDs.
    unsigned m_ReceivedDown = 0, m_ReceivedMotion = 0, m_ReceivedUp = 0;
    unsigned m_RejectedDevice = 0, m_PenEvents = 0;
    unsigned m_MaxContacts = 0, m_Cancellations = 0;
    unsigned m_WheelOutputs = 0, m_DragOutputs = 0, m_RightOutputs = 0;
    unsigned m_DiagnosticLines = 0;
    uint32_t m_LastDiagnostic = 0;
    bool m_DiagnosticDirty = false;
    const char* m_LastCancelReason = "none";
    bool m_MessageObserverInstalled = false;
    unsigned m_NativeDown = 0, m_NativeUp = 0, m_NativeMotion = 0, m_NativeMax = 0;
    unsigned m_NativeReadErrors = 0, m_PointerMessages = 0, m_NativeMessages = 0;
    std::set<std::pair<uintptr_t, DWORD>> m_NativeContacts;
};
#endif

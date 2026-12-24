"""Static integration guards; no app launch, build, settings access, or input injection."""
from pathlib import Path
import json
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]


def source(name):
    return (ROOT / name).read_text(encoding="utf-8")


class DesktopTouchGuards(unittest.TestCase):
    def test_brightness_void_method_and_readback(self):
        native = source("app/streaming/input/locallevels.cpp")
        self.assertEqual(native.count("->ExecMethod("), 1)
        self.assertIn("&parameters, &signature", native)
        self.assertIn("signature ? output.GetAddressOf() : nullptr", native)
        self.assertIn("if (!signature) return BrightnessCall::NoOutput", native)
        self.assertIn("job.status == 0 ? BrightnessCall::Success : BrightnessCall::Failed", native)
        readback = native.split('job.stage = "readback";', 1)[1]
        self.assertIn('find(wmi.Get(), L"WmiMonitorBrightness", target)', readback)
        self.assertIn('L"CurrentBrightness"', readback)
        self.assertNotIn("->ExecMethod(", readback)

    def test_level_overlay_is_local_and_bounded(self):
        code = source("app/streaming/input/desktoptouch.cpp")
        popup = code.split("void DesktopTouchController::showLevel", 1)[1].split(
            "void DesktopTouchController::tick", 1)[0]
        for guard in ("WS_EX_NOACTIVATE", "WS_EX_TRANSPARENT", "SW_SHOWNOACTIVATE",
                      "DeleteObject(bitmap)", "DeleteDC(dc)", "m_LevelLogs < 16", "kind != m_LastLevel"):
            self.assertIn(guard, popup)
        for effect in ("LiSend", "SetTimer(", "Sleep(", "ExecMethod(", "SetDeviceGammaRamp"):
            self.assertNotIn(effect, popup)
        overlay = source("app/streaming/input/leveloverlay.h")
        for mark in ("최소 %1%", "최대 %1%", "기본 100%", "변동 없음", "range.fraction(value)"):
            self.assertIn(mark, overlay)

    def test_four_contacts_stay_local(self):
        code = source("app/streaming/input/desktoptouch.cpp")
        self.assertIn("m_ContactIds.size() > 4", code)
        actions = code.split("void DesktopTouchController::multiAction", 1)[1].split("if (m_AbsoluteTouch &&", 1)[0]
        probe, real = actions.split("if (output.kind == G::Tap && m_Braking)", 1)
        for kind in ("ConfirmDisconnect", "Brightness", "VideoGamma", "Volume"):
            self.assertIn("case G::" + kind, probe)
            self.assertIn("return;", real.split("case G::" + kind, 1)[1].split("case G::", 1)[0])
        self.assertNotIn("LiSend", actions)
        native = source("app/streaming/input/locallevels.cpp")
        for guard in ("GetForegroundWindow() == owner", "job.cancelled", "eRender, eMultimedia",
                      "internalPanel(", "WmiMonitorBrightnessMethods", "if (match) return {}"):
            self.assertIn(guard, native)
        for forbidden in ("LiSend", "SendInput", "SetDeviceGammaRamp", "SetMute(", "ShellExecute"):
            self.assertNotIn(forbidden, native)

    def test_confirm_client_only_without_quitting_host(self):
        code = source("app/streaming/input/desktoptouch.cpp")
        self.assertIn("m_DisconnectRequested = index == DisconnectOnly", code)
        self.assertIn("SDLK_ESCAPE", code)
        session = source("app/streaming/session.cpp")
        self.assertIn("m_InputHandler->consumePromptInput(event)", session)
        self.assertIn("!m_Session->m_DisconnectOnly &&", session)
        self.assertIn("m_DisconnectOnly = true;", session)

    def test_gamma_uses_only_video_shaders(self):
        for shader in ("d3d11_yuv420_pixel.hlsl", "d3d11_yuv444_pixel_end.hlsli"):
            self.assertIn("inverseGamma != 1.0", source("app/shaders/" + shader))
        self.assertNotIn("inverseGamma", source("app/shaders/d3d11_overlay_pixel.hlsl"))
        for fmt in ("yuv420", "ayuv", "y410"):
            self.assertIn(b"inverseGamma", (ROOT / f"app/shaders/d3d11_{fmt}_pixel.fxc").read_bytes())

    def test_settings_default_off(self):
        prefs = source("app/settings/streamingpreferences.cpp")
        for name in ("desktoptouchtoolbar", "desktoptouchdrag"):
            self.assertIn(f'settings.value("{name}", false)', prefs)

    def test_windows_only_opt_in(self):
        inputs = source("app/streaming/input/input.cpp")
        self.assertIn("if (m_DesktopToolbarEnabled || m_DesktopTrackpadEnabled)", inputs)
        self.assertIn("if (m_DesktopTouch && m_DesktopTouch->finger(event)) return;", inputs)
        self.assertIn("if (m_AbsoluteTouchMode)", inputs)
        self.assertIn("#ifdef Q_OS_WIN32", source("app/streaming/input/desktoptouch.h"))

    def test_finger_mapping_and_pen_bypass(self):
        code = source("app/streaming/input/desktoptouch.cpp")
        self.assertNotIn("LiSendTouchEvent", code)
        self.assertIn('SDL_strcmp(name, "pen") == 0', code)
        self.assertIn("return false; // Preserve the existing native pen path.", code)
        self.assertIn("StreamUtils::scaleSourceToDestinationSurface", code)
        self.assertIn("LiSendMousePositionEvent", code)
        self.assertIn("LiSendMouseMoveAsMousePositionEvent", code)

    def test_stationary_anchor_never_starts_direct_press_on_timer(self):
        policy = source("app/streaming/input/touchgestures.h")
        tick = policy.split("void tick(", 1)[1].split("void up(", 1)[0]
        self.assertIn("waiting && uint32_t(now - motionStarted) >= waitForPair()", tick)
        self.assertNotIn("LeftDown", tick)
        self.assertNotIn("DragPolicy", source("app/streaming/input/desktoptouch.cpp"))

    def test_hold_requires_primary_contact_and_scroll_is_cancelled(self):
        policy = source("app/streaming/input/touchgestures.h")
        self.assertIn("if (f == &fingers[0])", policy)
        self.assertIn("else mode = Held;", policy)
        code = source("app/streaming/input/desktoptouch.cpp")
        cancel = code.split("void DesktopTouchController::cancelGesture", 1)[1].split("void DesktopTouchController::reset", 1)[0]
        self.assertIn("m_Scroll.cancel()", cancel)
        self.assertIn("m_Gestures.cancel(", cancel)
        self.assertIn("m_Scroll.release(now)", code)
        self.assertIn("G::Tap && m_Braking", code)
        self.assertIn("m_Scroll.tick(now)", code)
        self.assertIn("LiSendHighResScrollEvent", code)
        self.assertIn("desktopTouchWaitMillis()", source("app/streaming/session.cpp"))
        self.assertIn("desktopScrollPercent", source("app/gui/SettingsView.qml"))

    def test_direct_multifinger_drag_accumulates_absolute_position(self):
        code = source("app/streaming/input/desktoptouch.cpp")
        block = code.split("void DesktopTouchController::multiAction", 1)[1].split("bool DesktopTouchController::finger", 1)[0]
        self.assertIn("m_MultiPosition = {output.x, output.y}", block)
        direct = block.split("if (m_AbsoluteTouch) {", 1)[1].split("else {", 1)[0]
        self.assertIn("m_MultiPosition.x + output.x", direct)
        self.assertIn("position(float(m_MultiPosition.x", direct)
        self.assertNotIn("move(output", direct)

    def test_toolbar_consumes_touch_and_does_not_activate(self):
        code = source("app/streaming/input/desktoptouch.cpp")
        for guard in ("WS_EX_NOACTIVATE", "MA_NOACTIVATE", "CloseTouchInputHandle", "SWP_NOACTIVATE", "DesktopTouch::isPointerPromotedMouse"):
            self.assertIn(guard, code)
        self.assertNotIn("HTTRANSPARENT", code)
        self.assertNotIn("SetForegroundWindow", code)

    def test_input_diagnostics_precede_device_filter_and_are_bounded(self):
        code = source("app/streaming/input/input.cpp").split("void SdlInputHandler::handleTouchFingerEvent", 1)[1]
        self.assertLess(code.index("observeFinger"), code.index("!= SDL_TOUCH_DEVICE_DIRECT"))
        diagnostics = source("app/streaming/input/desktoptouch.cpp").split("void DesktopTouchController::logInputDiagnostics", 1)[1].split("bool DesktopTouchController::ready", 1)[0]
        self.assertIn("m_DiagnosticLines >= 64", diagnostics)
        self.assertIn("< 5000", diagnostics)
        self.assertIn("maxContacts=", diagnostics)
        self.assertIn("lastCancel=", diagnostics)
        for private in ("event->x", "event->y", "fingerId", "touchId"):
            self.assertNotIn(private, diagnostics)

    def test_dedicated_file_starts_before_controller_gate(self):
        code = source("app/streaming/input/input.cpp").split("void SdlInputHandler::setWindow", 1)[1]
        self.assertLess(code.index("m_TouchDiagnostic.open"), code.index("if (m_DesktopToolbarEnabled"))
        self.assertLess(code.index("stage=setWindow"), code.index("new DesktopTouchController"))
        self.assertIn('QDir::temp().filePath', code)
        writer = source("app/streaming/input/touchdiagnostics.h")
        self.assertIn("stream.flush()", writer)
        self.assertNotIn("SDL_Log", writer)
        self.assertIn("lines >= 256", writer)

    def test_native_observer_does_not_consume_or_inject_input(self):
        code = source("app/streaming/input/desktoptouch.cpp")
        observer = code.split("void SDLCALL DesktopTouchController::observeWindowsMessage", 1)[1].split("void DesktopTouchController::observeFinger", 1)[0]
        self.assertIn("window != self->m_Owner", observer)
        self.assertIn("GetTouchInputInfo", observer)
        for forbidden in ("CloseTouchInputHandle", "LiSend", "SetCapture", "finger(", "RegisterTouchWindow"):
            self.assertNotIn(forbidden, observer)
        self.assertIn("SDL_SetWindowsMessageHook(nullptr, nullptr)", code)
        self.assertIn("m_Input.desktopTouchDiagnosticPath()", code)

    def test_actions_and_modifier_bounds(self):
        code = source("app/streaming/input/desktoptouch.cpp")
        self.assertEqual(code.count("i >= 20 && i <= 22 && m_Modifiers[i - 20]"), 2)
        reset = code.split("void DesktopTouchController::reset()", 1)[1].split("void DesktopTouchController::position", 1)[0]
        self.assertNotIn("index ==", reset)
        for index in (23, 24):
            self.assertIn(f"if (index == {index})", code)
        self.assertIn("m_DesktopTouch->reset()", source("app/streaming/input/keyboard.cpp"))

    def test_gesture_help_uses_qml_line_breaks(self):
        qml = source("app/gui/SettingsView.qml")
        help_text = next(line for line in qml.splitlines() if "한 손가락으로 커서를" in line)
        self.assertEqual(help_text.count(r"\n"), 3)
        self.assertNotIn(r"\\n", help_text)
        for label in ("← 복사", "→ 붙여넣기", "↑ 전체 선택", "↓ 실행 취소"):
            self.assertIn(label, help_text)

    def test_touch_probe_precedes_host_dispatch(self):
        code = source("app/streaming/input/desktoptouch.cpp")
        action = code.split("void DesktopTouchController::multiAction", 1)[1].split("bool DesktopTouchController::finger", 1)[0]
        guard = action.split("if (m_Testing) {", 1)[1].split("if (output.kind == G::Tap && m_Braking)", 1)[0]
        for effect in ("LiSend", "m_Scroll.sample", "m_Actions.push_back"):
            self.assertNotIn(effect, guard)
            self.assertLess(action.index("if (m_Testing)"), action.index(effect))
        self.assertIn("case G::Copy:", guard)
        self.assertIn("case G::Keyboard:", guard)
        self.assertIn("if (m_Testing) return 26;", code)
        self.assertIn('cancelGesture("gesture-test");', code)

    def test_local_keyboard_and_unicode_labels(self):
        code = source("app/streaming/input/desktoptouch.cpp")
        for guard in ("GetSystemDirectoryW", "ShellExecuteW", 'L"\\\\osk.exe"'):
            self.assertIn(guard, code)
        for forbidden in ("SendInput(", "keybd_event(", "RegSetValue", "runas", "system("):
            self.assertNotIn(forbidden, code)
        literals = re.findall(r'L("(?:[^"\\]|\\.)*")', code)
        labels = [json.loads(value) for value in literals]
        self.assertIn("키보드", labels)
        self.assertIn("전체 해제", labels)
        self.assertIn("\n한 번", labels)
        self.assertIn("\n고정", labels)
        self.assertFalse(any("??" in label for label in labels))
        qml = source("app/gui/SettingsView.qml")
        self.assertIn("Windows 터치 단축키 바", qml)
        self.assertNotIn('Windows ??', qml)

    def test_ci_gate_precedes_application_build_and_packaging(self):
        ci = source(".github/workflows/build-win-mac.yml")
        self.assertLess(ci.index("scripts\\test-desktop-touch.bat"), ci.index("Build x64 binaries"))
        self.assertNotIn("continue-on-error", ci)
        script = source("scripts/test-desktop-touch.bat")
        self.assertIn("/UNDEBUG", script)
        self.assertIn("if not \"%errorlevel%\"==\"0\" exit /b 1", script)
        self.assertIn("test_desktop_touch_guards.py", script)


if __name__ == "__main__":
    unittest.main(verbosity=2)

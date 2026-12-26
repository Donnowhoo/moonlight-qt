#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <cstring>

// Desktop Suite OSD v1. A short-lived, click-through status card. No input hook.
namespace DesktopSuite {
enum class Mode { Absolute, Relative, Direct, Native, Pen, Locked, Busy, RemoteOnly };
struct Notice {
    HWND window = nullptr;
    Mode mode = Mode::Native;
    int dpi = 96;
    Notice() = default;
    Notice(const Notice&) = delete;
    Notice& operator=(const Notice&) = delete;
    ~Notice() { hide(); }
    int px(int value) const { return MulDiv(value, dpi, 96); }
    void hide() { if (window) DestroyWindow(window); }
    static LRESULT CALLBACK procedure(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* info = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(info->lpCreateParams));
        }
        auto* self = reinterpret_cast<Notice*>(GetWindowLongPtrW(w, GWLP_USERDATA));
        if (!self) return DefWindowProcW(w, msg, wp, lp);
        if (msg == WM_NCHITTEST) return HTTRANSPARENT;
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_TIMER && wp == 1) { DestroyWindow(w); return 0; }
        if (msg == WM_NCDESTROY) {
            SetWindowLongPtrW(w, GWLP_USERDATA, 0);
            if (self->window == w) self->window = nullptr;
        }
        if (msg == WM_PAINT) {
            PAINTSTRUCT p{};
            HDC dc = BeginPaint(w, &p);
            self->paint(dc);
            EndPaint(w, &p);
            return 0;
        }
        return DefWindowProcW(w, msg, wp, lp);
    }
    void paint(HDC dc) const {
        const bool touch = mode == Mode::Direct || mode == Mode::Native || mode == Mode::Pen;
        const COLORREF accent = mode == Mode::Native || mode == Mode::Busy ? RGB(253,195,86) :
                                mode == Mode::Pen ? RGB(188,165,255) : RGB(52,211,153);
        const wchar_t* label = touch ? L"DirectTouch   /   \uc785\ub825 \ubaa8\ub4dc" : L"Moonlight   /   \ub9c8\uc6b0\uc2a4 \ubaa8\ub4dc";
        const wchar_t* value = L"\uc808\ub300\uc88c\ud45c";
        if (mode == Mode::Relative) value = L"\uc0c1\ub300\uc88c\ud45c";
        if (mode == Mode::Direct) value = L"\uc9c1\uc811 \ud130\uce58";
        if (mode == Mode::Native) value = L"\uae30\ubcf8 \ud130\uce58";
        if (mode == Mode::Pen) value = L"S\ud39c";
        if (mode == Mode::Locked) value = L"\uc808\ub300\uc88c\ud45c \uace0\uc815";
        if (mode == Mode::Busy) value = L"\uc190\uc744 \ub5bc\uace0 \uc804\ud658";
        if (mode == Mode::RemoteOnly) value = L"\uc808\ub300\uc88c\ud45c";
        const wchar_t* sub = touch ? (mode == Mode::Pen ? L"\ud39c \uc785\ub825" : mode == Mode::Direct ? L"\uc81c\uc2a4\ucc98 \uc0ac\uc6a9" : L"Windows \uc785\ub825") :
                             mode == Mode::Busy ? L"\uc785\ub825 \uc911" : mode == Mode::Locked ? L"\ub4c0\uc5bc \ubaa8\ub2c8\ud130" :
                             mode == Mode::Absolute ? L"\ub85c\uceec \ucee4\uc11c" : L"\uc6d0\uaca9 \ucee4\uc11c";
        auto block = [&](int x, int y, int width, int height, int radius, COLORREF color) {
            auto oldBrush = SelectObject(dc, GetStockObject(DC_BRUSH));
            auto oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
            SetDCBrushColor(dc, color);
            RoundRect(dc, px(x), px(y), px(x+width), px(y+height), px(radius*2), px(radius*2));
            SelectObject(dc, oldBrush); SelectObject(dc, oldPen);
        };
        auto text = [&](const wchar_t* str, int x, int right, int top, int height, int size, COLORREF color, UINT align) {
            HFONT font = CreateFontW(-px(size),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Malgun Gothic");
            if (!font) return;
            auto old = SelectObject(dc,font);
            SetTextColor(dc,color); SetBkMode(dc,TRANSPARENT);
            RECT r{px(x),px(top),px(right),px(top+height)};
            DrawTextW(dc,str,-1,&r,DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|align);
            SelectObject(dc,old); DeleteObject(font);
        };
        block(0,0,380,72,14,RGB(46,46,46));
        block(1,1,378,70,13,RGB(28,28,28));
        block(23,20,32,32,16,RGB(53,53,53));
        text(mode == Mode::Pen ? L"\u270e" : touch ? L"\u25ce" : mode == Mode::Relative ? L"\u2725" : L"\u2196",22,56,17,38,24,accent,DT_CENTER);
        text(label,71,244,11,20,10,RGB(136,136,136),DT_LEFT);
        text(sub,71,246,30,23,14,RGB(240,240,240),DT_LEFT);
        block(71,54,152,6,3,accent);
        text(value,234,357,0,72,16,RGB(255,255,255),DT_RIGHT);
    }
    void show(Mode next, HWND owner = nullptr) {
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTOPRIMARY), &info)) return;
        RECT region = info.rcWork;
        if (owner) {
            RECT client{};
            if (!GetClientRect(owner,&client)) return;
            MapWindowPoints(owner,nullptr,reinterpret_cast<POINT*>(&client),2);
            if (!IntersectRect(&region,&client,&info.rcWork)) return;
        }
        constexpr wchar_t name[] = L"DesktopSuite.ModeNotice.v1";
        WNDCLASSEXW cls{};
        cls.cbSize = sizeof(cls);
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpfnWndProc = procedure;
        cls.lpszClassName = name;
        if (!window && !RegisterClassExW(&cls) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return;
        if (!window) window = CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,
            name,L"",WS_POPUP|WS_DISABLED,0,0,1,1,owner,nullptr,cls.hInstance,this);
        if (!window) return;
        mode = next;
        using DpiFn = UINT (WINAPI*)(HWND);
        DpiFn getDpi = nullptr;
        auto symbol = GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
        static_assert(sizeof(getDpi) == sizeof(symbol), "Win32 ABI");
        std::memcpy(&getDpi, &symbol, sizeof(symbol));
        const int scale = getDpi ? static_cast<int>(getDpi(owner ? owner : window)) : 96;
        dpi = (std::min)({scale > 0 ? scale : 96, MulDiv(region.right-region.left,96,380), MulDiv(region.bottom-region.top,96,122)});
        if (dpi < 48) { hide(); return; }
        const int width=px(380), height=px(72);
        HRGN mask = CreateRoundRectRgn(0,0,width+1,height+1,px(28),px(28));
        if (!mask || !SetWindowRgn(window,mask,FALSE)) {
            if (mask) DeleteObject(mask);
            hide(); return;
        }
        if (!SetLayeredWindowAttributes(window,0,240,LWA_ALPHA) ||
            !SetTimer(window,1,2000,nullptr) ||
            !SetWindowPos(window,HWND_TOPMOST,region.left+(region.right-region.left-width)/2,
                          region.bottom-height-px(50),width,height,SWP_NOACTIVATE|SWP_SHOWWINDOW)) {
            hide(); return;
        }
        InvalidateRect(window,nullptr,FALSE);
    }
};
} // namespace DesktopSuite

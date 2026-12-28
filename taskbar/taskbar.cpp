// TaskbarAutohide: slides the Windows 11 taskbar out of view and back, also when it sits on the top or a side of the
// screen (Windows' own auto-hide only works with a bottom taskbar). One exe, nothing else needed. Works on its own;
// UtilMax only starts and stops it.
//
//   TaskbarAutohide.exe             run (hidden window, no icon)
//   TaskbarAutohide.exe --toggle    pin / unpin the running copy, like a double-click on empty taskbar space
//   TaskbarAutohide.exe --quit      close the running copy (the taskbar is put back first)
//   TaskbarAutohide.exe --selftest  checks
//
// How: the taskbar's content window is a child of the taskbar window; moving it out of the taskbar's edge slides the
// bar away (Explorer itself ignores a move of the taskbar window, but not of this child). Once hidden, the taskbar
// window is clipped to a thin strip so clicks reach the windows below, and the screen space the taskbar reserved is
// given to windows. Windows' snapping still lays windows out in the old area, so a window that lands on a cell of it is
// moved to the same cell of the full area, once Windows has grouped it with the others. Touch the screen edge to bring the bar back.
//
// Changing the space windows get (SPI_SETWORKAREA) makes Windows stop every window for about half a second, whoever asks; announcing
// it to all windows takes seconds more when one is slow to answer. So it is done once, unannounced, when nobody has touched the mouse or
// keyboard for a few seconds; pinning and unpinning only move the windows themselves, along with the bar. Some can't be got out from under the
// pinned bar that way: those that lay their content out by the space Windows knows of, and those run as administrator. While such a window is the
// maximized one in front, Windows is told the real space and lays all maximized windows out itself (the TRUE in that call). Not always: it doesn't
// let them be moved up past that space, so unpinning would begin with the pause every time.
//
// Pinned (double-click empty taskbar space, or --toggle): the bar stays, windows keep their normal space, snapping is left
// alone. Double-click again to unpin.
// Settings: HKCU\Software\TaskbarAutohide (DWORDs): HideDelay ms 500, RevealDelay ms 0, SlideMs 220, PeekPx 2,
// Reclaim 1 (give the space to windows), FixSnap 1, DoubleClickPin 1, Pinned 0, Desktop 1 (stay out while no window is open on the screen), Back 40 (black tint behind the bar in %, 0: none; with a see-through, blurred taskbar 40 looks like a dark glass Start menu).
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <dwmapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static const wchar_t* kKey = L"Software\\TaskbarAutohide";
enum { WM_APP_TOGGLE = WM_APP + 1, WM_APP_SNAPPING };   // snapping: from Zones, Windows is about to snap window w
enum class Edge { Top, Bottom, Left, Right };

static double NowF() { static LARGE_INTEGER f = [] { LARGE_INTEGER q; QueryPerformanceFrequency(&q); return q; }(); LARGE_INTEGER c; QueryPerformanceCounter(&c); return c.QuadPart * 1000.0 / f.QuadPart; }   // ms
static ULONGLONG NowMs() { return (ULONGLONG)NowF(); }   // (not GetTickCount64: that moves in steps of 16 ms, two frames of a 144 Hz screen)

// ---------------------------------------------------------------- settings
struct Cfg { int hideDelay = 500, revealDelay = 0, slideMs = 220, peek = 2, back = 40; bool reclaim = true, fixSnap = true, dblPin = true, desktop = true, pinned = false; };
static Cfg gCfg; static CRITICAL_SECTION gCs;

static DWORD Dw(const wchar_t* n, DWORD def) { DWORD v, s = 4; return !RegGetValueW(HKEY_CURRENT_USER, kKey, n, RRF_RT_REG_DWORD, nullptr, &v, &s) ? v : def; }
static int Clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void LoadCfg() {
    Cfg c; c.hideDelay = Clampi((int)Dw(L"HideDelay", 500), 0, 10000); c.revealDelay = Clampi((int)Dw(L"RevealDelay", 0), 0, 5000);
    c.slideMs = Clampi((int)Dw(L"SlideMs", 220), 30, 2000); c.peek = Clampi((int)Dw(L"PeekPx", 2), 1, 20); c.back = Clampi((int)Dw(L"Back", 40), 0, 100);
    c.reclaim = Dw(L"Reclaim", 1) != 0; c.fixSnap = Dw(L"FixSnap", 1) != 0; c.dblPin = Dw(L"DoubleClickPin", 1) != 0; c.desktop = Dw(L"Desktop", 1) != 0; c.pinned = Dw(L"Pinned", 0) != 0;
    EnterCriticalSection(&gCs); gCfg = c; LeaveCriticalSection(&gCs);
}
static Cfg Get() { EnterCriticalSection(&gCs); Cfg c = gCfg; LeaveCriticalSection(&gCs); return c; }
static void SetPinned(bool p) {
    DWORD v = p; RegSetKeyValueW(HKEY_CURRENT_USER, kKey, L"Pinned", REG_DWORD, &v, 4);
    EnterCriticalSection(&gCs); gCfg.pinned = p; LeaveCriticalSection(&gCs);
}

// ---------------------------------------------------------------- geometry (pure, checked by --selftest)
static Edge DetectEdge(const RECT& b, const RECT& m) {
    int w = b.right - b.left, h = b.bottom - b.top;
    if (w >= h) return (b.top - m.top) <= (m.bottom - b.bottom) ? Edge::Top : Edge::Bottom;
    return (b.left - m.left) <= (m.right - b.right) ? Edge::Left : Edge::Right;
}
static bool InEdgeStrip(const POINT& pt, const RECT& m, Edge e, int px) {
    if (!PtInRect(&m, pt)) return false;
    switch (e) { case Edge::Top: return pt.y < m.top + px; case Edge::Bottom: return pt.y >= m.bottom - px; case Edge::Left: return pt.x < m.left + px; default: return pt.x >= m.right - px; }
}
static RECT WithEdge(RECT r, const RECT& bar, const RECT& m, Edge e, bool full) {   // r with the taskbar's side at the screen edge (full) or at the bar; other sides are other programs' business (a dock)
    switch (e) { case Edge::Top: r.top = full ? m.top : bar.bottom; break; case Edge::Bottom: r.bottom = full ? m.bottom : bar.top; break; case Edge::Left: r.left = full ? m.left : bar.right; break; default: r.right = full ? m.right : bar.left; }
    return r;
}
// A snapped window's visible frame `vb` sitting exactly on a cell (halves, thirds, quarters) of the old area `stale`
// -> the same cell of the full area. false if it isn't on a cell, is the whole area, or is already there.
static bool MapSnapCell(const RECT& stale, const RECT& full, const RECT& vb, RECT* out) {
    static const double fx[] = {0, 1.0 / 3, 0.5, 2.0 / 3, 1}, fy[] = {0, 0.5, 1};
    double sw = stale.right - stale.left, sh = stale.bottom - stale.top, tw = full.right - full.left, th = full.bottom - full.top; const double tol = 3;
    auto at = [&](LONG a, double b) { return std::fabs((double)a - b) <= tol; };
    for (int x1 = 0; x1 < 5; x1++) for (int x2 = x1 + 1; x2 < 5; x2++) for (int y1 = 0; y1 < 3; y1++) for (int y2 = y1 + 1; y2 < 3; y2++) {
        if (!at(vb.left, stale.left + fx[x1] * sw) || !at(vb.right, stale.left + fx[x2] * sw) || !at(vb.top, stale.top + fy[y1] * sh) || !at(vb.bottom, stale.top + fy[y2] * sh)) continue;
        if (x1 == 0 && x2 == 4 && y1 == 0 && y2 == 2) return false;
        RECT n = {(LONG)std::lround(full.left + fx[x1] * tw), (LONG)std::lround(full.top + fy[y1] * th), (LONG)std::lround(full.left + fx[x2] * tw), (LONG)std::lround(full.top + fy[y2] * th)};
        if (n.left == vb.left && n.top == vb.top && n.right == vb.right && n.bottom == vb.bottom) return false;
        *out = n; return true;
    }
    return false;
}

// ---------------------------------------------------------------- moving the taskbar
struct Bar {
    HWND tray = nullptr; bool primary = false, shown = true, hasRegion = false, desk = false; ULONGLONG deskAt = 0; double sent = 0;   // sent: when a double-click told it to go; the mouse, still there, doesn't hold it until it has left once
    double p = 0, from = 0, to = 0, animStart = 0; ULONGLONG wantSince = 0, lastWanted = 0, lastVerify = 0; int appliedPx = -100000; int size = 0;
    RECT rect{};
};
static HWND Bridge(HWND tray) { return FindWindowExW(tray, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr); }

// The bar comes out in front of windows that are always on top too. Not when Windows has taken it down itself: a full-screen app is in front.
static void Front(HWND tray) { if (GetWindowLongPtrW(tray, GWL_EXSTYLE) & WS_EX_TOPMOST) SetWindowPos(tray, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS); }
static void ApplyOffset(Bar& bar, Edge e, int hidden, bool fully, int peek) {
    if (HWND b = Bridge(bar.tray)) {
        int x = 0, y = 0;
        switch (e) { case Edge::Top: y = -hidden; break; case Edge::Bottom: y = hidden; break; case Edge::Left: x = -hidden; break; default: x = hidden; }
        SetWindowPos(b, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);   // (async: Explorer being busy must not hold the windows up)
    }
    if (fully && !bar.hasRegion) {   // clicks reach what's below; only the sliver stays the taskbar's
        RECT wr; GetWindowRect(bar.tray, &wr); int w = wr.right - wr.left, h = wr.bottom - wr.top; HRGN r;
        switch (e) { case Edge::Top: r = CreateRectRgn(0, 0, w, peek); break; case Edge::Bottom: r = CreateRectRgn(0, h - peek, w, h); break; case Edge::Left: r = CreateRectRgn(0, 0, peek, h); break; default: r = CreateRectRgn(w - peek, 0, w, h); }
        if (!SetWindowRgn(bar.tray, r, TRUE)) DeleteObject(r);
        bar.hasRegion = true;
    } else if (!fully && bar.hasRegion) { SetWindowRgn(bar.tray, nullptr, TRUE); bar.hasRegion = false; }
    bar.appliedPx = hidden;
}
static void RestoreBar(Bar& bar) {
    if (!IsWindow(bar.tray)) return;
    if (bar.hasRegion) { SetWindowRgn(bar.tray, nullptr, TRUE); bar.hasRegion = false; }
    if (HWND b = Bridge(bar.tray)) SetWindowPos(b, nullptr, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    bar.appliedPx = 0;
}

// Start, Search, the notification area, a taskbar menu or a jump list is open or has focus: the bar stays.
static bool KeepOpen(bool overBar) {
    HWND f = GetForegroundWindow(); if (!f) return false;
    wchar_t cls[96] = L""; GetClassNameW(f, cls, 96);
    static const wchar_t* k[] = {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"TopLevelWindowForOverflowXamlIsland", L"NotifyIconOverflowWindow", L"#32768", L"Xaml_WindowedPopupClass",
                                 L"TaskListThumbnailWnd", L"TaskListOverlayWnd", L"Windows.UI.Core.CoreWindow", L"XamlExplorerHostIslandWindow", L"ControlCenterWindow"};
    for (auto c : k) if (!wcscmp(cls, c)) return !wcsncmp(cls, L"Shell_", 6) ? overBar : true;   // (a click leaves the taskbar itself focused: that alone must not hold it open)
    DWORD pid = 0; GetWindowThreadProcessId(f, &pid); bool hit = false;
    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t path[MAX_PATH]; DWORD n = MAX_PATH;
        if (QueryFullProcessImageNameW(h, 0, path, &n)) { const wchar_t* b = wcsrchr(path, L'\\'); b = b ? b + 1 : path;
            for (auto p : {L"StartMenuExperienceHost.exe", L"SearchHost.exe", L"ShellExperienceHost.exe"}) if (!_wcsicmp(b, p)) hit = true; }
        CloseHandle(h);
    }
    return hit;
}

// Nothing but the desktop on that screen: minimized windows don't count, nor those behind a desktop brought up with Win+D.
static bool OnDesktop(HMONITOR m) {
    struct Q { HMONITOR m; bool any; } q = {m, false};
    EnumWindows([](HWND h, LPARAM l) -> BOOL {   // front to back
        Q& q = *(Q*)l; LONG_PTR st = GetWindowLongPtrW(h, GWL_STYLE), ex = GetWindowLongPtrW(h, GWL_EXSTYLE); if (!(st & WS_VISIBLE) || (st & WS_MINIMIZE)) return TRUE;
        wchar_t cls[64] = L""; GetClassNameW(h, cls, 64); if (!wcscmp(cls, L"Progman")) return FALSE;
        if ((ex & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT)) || !wcsncmp(cls, L"Shell_", 6) || !wcscmp(cls, L"WorkerW") || MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST) != q.m) return TRUE;
        RECT r; DWORD cloaked = 0; if (!GetWindowRect(h, &r) || r.right - r.left < 100 || r.bottom - r.top < 60) return TRUE;
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked); if (cloaked) return TRUE;
        q.any = true; return FALSE;
    }, (LPARAM)&q);
    return !q.any;
}

// ---------------------------------------------------------------- snapped windows
static CRITICAL_SECTION gPendCs; static std::vector<std::pair<HWND, ULONGLONG>> gPending;   // window, when it last moved
static HWND volatile gDrag = nullptr, gSnapping = nullptr;   // the window being dragged, the one Zones has Windows snap
static DWORD gHookThread = 0; static volatile LONG gDblX = -1, gDblY = -1; static volatile LONG gDblAt = 0;

static void CALLBACK WinEvent(HWINEVENTHOOK, DWORD ev, HWND h, LONG idObject, LONG idChild, DWORD, DWORD) {
    if (idObject != OBJID_WINDOW || idChild != 0 || !h) return;
    if (ev == EVENT_SYSTEM_MOVESIZESTART) { gDrag = h; return; }
    if (ev == EVENT_SYSTEM_MOVESIZEEND) gDrag = nullptr;
    ULONGLONG now = NowMs(); EnterCriticalSection(&gPendCs);
    bool found = false; for (auto& p : gPending) if (p.first == h) { p.second = now; found = true; break; }
    if (!found && gPending.size() < 64) gPending.emplace_back(h, now);
    LeaveCriticalSection(&gPendCs);
}
// two quick left clicks on the same spot: handed to the worker, which decides whether it was empty taskbar space
static LRESULT CALLBACK MouseLL(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION && w == WM_LBUTTONDOWN) {
        static DWORD t0 = 0; static POINT p0{-9999, -9999}; const MSLLHOOKSTRUCT* m = (const MSLLHOOKSTRUCT*)l;
        if (t0 && m->time - t0 <= GetDoubleClickTime() && std::abs(m->pt.x - p0.x) <= GetSystemMetrics(SM_CXDOUBLECLK) && std::abs(m->pt.y - p0.y) <= GetSystemMetrics(SM_CYDOUBLECLK)) {
            InterlockedExchange(&gDblX, m->pt.x); InterlockedExchange(&gDblY, m->pt.y); InterlockedExchange(&gDblAt, 1); t0 = 0;
        } else { t0 = m->time; p0 = m->pt; }
    }
    return CallNextHookEx(nullptr, code, w, l);
}
static DWORD WINAPI HookThread(LPVOID) {
    gHookThread = GetCurrentThreadId();
    HWINEVENTHOOK a = SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND, nullptr, WinEvent, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    HWINEVENTHOOK b = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, WinEvent, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    HHOOK m = SetWindowsHookExW(WH_MOUSE_LL, MouseLL, GetModuleHandleW(nullptr), 0);
    MSG msg; while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    if (m) UnhookWindowsHookEx(m);
    if (a) UnhookWinEvent(a);
    if (b) UnhookWinEvent(b);
    return 0;
}
// A window resting against the pinned bar's line -> the same window reaching the screen edge. snapped: only one that also
// touches a side of the screen (some, like Terminal, size themselves in whole characters and miss Windows' halves by a few px).
static bool Stretch(const RECT& normal, const RECT& full, Edge e, const RECT& vb, bool snapped, RECT* out) {
    auto at = [](LONG a, LONG b, int tol) { return std::abs((int)(a - b)) <= tol; }; bool flat = e == Edge::Top || e == Edge::Bottom;
    if (snapped && !(flat ? at(vb.left, full.left, 3) || at(vb.right, full.right, 3) : at(vb.top, full.top, 3) || at(vb.bottom, full.bottom, 3))) return false;
    *out = vb;
    switch (e) { case Edge::Top: if (!at(vb.top, normal.top, 3)) return false; out->top = full.top; break; case Edge::Bottom: if (!at(vb.bottom, normal.bottom, 3)) return false; out->bottom = full.bottom; break;
                 case Edge::Left: if (!at(vb.left, normal.left, 3)) return false; out->left = full.left; break; default: if (!at(vb.right, normal.right, 3)) return false; out->right = full.right; }
    return !EqualRect(out, &vb);
}
struct Area { RECT bar, mon, full, normal; Edge e; };   // full: what windows get while the bar hides; normal: while it is pinned
// async: a hung window holds nothing up. A maximized one isn't asked: Chrome and the apps built on it answer with all the space Windows knows of,
// which is the whole screen even while the bar is pinned, and would stay under it.
static void Move(HWND h, const RECT& r, bool layout = false) { bool z = IsZoomed(h); SetWindowPos(h, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, UINT(SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS | (z ? SWP_NOSENDCHANGING : 0) | (z && layout ? SWP_FRAMECHANGED : 0))); }   // layout: it also works out again where its content goes
static RECT Outer(const RECT& want, const RECT& wr, const RECT& vb) { return {want.left + wr.left - vb.left, want.top + wr.top - vb.top, want.right + wr.right - vb.right, want.bottom + wr.bottom - vb.bottom}; }   // visible frame -> window, with its invisible borders
// A maximized window's rect `w` with the taskbar's side at the edge of `area` (it reaches a border's width past it, as it does on the other sides).
static RECT MaxRect(RECT w, const RECT& area, const RECT& mon, Edge e) {
    bool side = e == Edge::Left || e == Edge::Right; LONG o = side ? mon.top - w.top : mon.left - w.left; if (o < 0 || o > 32) o = 0;
    w.right = std::min(w.right, area.right + o); w.bottom = std::min(w.bottom, area.bottom + o);   // (restored from minimized it's back at its place, but at its full size: past the screen's far side)
    switch (e) { case Edge::Top: w.top = area.top - o; break; case Edge::Bottom: w.bottom = area.bottom + o; break; case Edge::Left: w.left = area.left - o; break; default: w.right = area.right + o; }
    return w;
}
// One that puts itself back each time is let be after three goes. It does so at once: anything later is somebody maximizing it again.
static bool Again(HWND h, ULONGLONG now) { static HWND who = nullptr; static int times = 0; static ULONGLONG last = 0; if (who != h || now - last > 250) times = 0; who = h; last = now; return ++times <= 3; }
// Where a window belongs, if that isn't where it is (wr -> to). change: the bar was just pinned or unpinned (else the window itself moved).
static bool Target(HWND h, const Area& a, bool pinned, bool fixSnap, bool change, RECT& wr, RECT& to) {
    LONG_PTR st = GetWindowLongPtrW(h, GWL_STYLE), ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (!(st & WS_VISIBLE) || (st & (WS_MINIMIZE | WS_CHILD)) || !(st & (WS_CAPTION | WS_THICKFRAME)) || (ex & WS_EX_TOOLWINDOW)) return false;
    wchar_t cls[64] = L""; GetClassNameW(h, cls, 64); if (!wcsncmp(cls, L"Shell_", 6) || !wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW")) return false;
    MONITORINFO mi{sizeof mi}; GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi); if (!EqualRect(&mi.rcMonitor, &a.mon)) return false;
    RECT vb, n, x; if (!GetWindowRect(h, &wr) || FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &vb, sizeof vb))) return false;
    if (EqualRect(&wr, &a.mon) && (st & WS_CAPTION) != WS_CAPTION) return false;   // full screen
    if (st & WS_MAXIMIZE) {
        to = MaxRect(wr, pinned ? a.normal : a.full, a.mon, a.e); if (EqualRect(&to, &wr)) return false;
        return change || Again(h, NowMs());
    }
    if (!pinned) {
        if ((fixSnap && MapSnapCell(a.normal, a.full, vb, &n)) || ((change || fixSnap) && (st & WS_THICKFRAME) && Stretch(a.normal, a.full, a.e, vb, !change, &n))) { to = Outer(n, wr, vb); return true; }
        return false;
    }
    if (change && fixSnap && MapSnapCell(a.full, a.normal, vb, &n)) { to = Outer(n, wr, vb); return true; }
    if ((ex & WS_EX_TOPMOST) || !IntersectRect(&x, &vb, &a.bar)) return false;   // behind the pinned bar: pulled out from under it
    n = WithEdge(vb, a.bar, a.mon, a.e, false);
    if (!(st & WS_THICKFRAME) || n.right - n.left < 200 || n.bottom - n.top < 120) { n = vb; OffsetRect(&n, a.e == Edge::Left ? a.bar.right - vb.left : a.e == Edge::Right ? a.bar.left - vb.right : 0, a.e == Edge::Top ? a.bar.bottom - vb.top : a.e == Edge::Bottom ? a.bar.top - vb.bottom : 0); }   // can't shrink: moved
    to = Outer(n, wr, vb); return true;
}
// Where a window's content is. An app without Windows' own title bar may lay itself out by the space Windows knows of (Epic Games, EA) or by a place of
// its own choice (Steam), not by where its window is: then moving the window doesn't get it out from under the pinned bar.
static bool Content(HWND h, RECT* c) { if (!GetClientRect(h, c)) return false; MapWindowPoints(h, nullptr, (POINT*)c, 2); return true; }
static bool Fits(const RECT& c, const RECT& space) { return c.left >= space.left - 1 && c.top >= space.top - 1 && c.right <= space.right + 1 && c.bottom <= space.bottom + 1; }
static bool SticksOut(const RECT& c, const RECT& w, Edge e) { return e == Edge::Top ? c.top < w.top : e == Edge::Bottom ? c.bottom > w.bottom : e == Edge::Left ? c.left < w.left : c.right > w.right; }   // out of its own window, on the bar's side
static bool SticksOut(HWND h, const RECT& w, Edge e) { RECT c; return Content(h, &c) && SticksOut(c, w, e); }
// The maximized window in front (what's behind it isn't seen and can wait). fits: its content is in the space beside the pinned bar. moving: it isn't where
// it belongs yet, or never will be: one run as administrator may not be moved.
static HWND FrontMax(const Area& a, bool* fits, bool* moving) {
    struct Q { const Area* a; HWND h; bool *fits, *moving; } q = {&a, nullptr, fits, moving};
    EnumWindows([](HWND h, LPARAM l) -> BOOL {   // front to back
        Q& q = *(Q*)l; if (!IsZoomed(h) || !IsWindowVisible(h) || IsHungAppWindow(h)) return TRUE;
        DWORD cloaked = 0; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked); if (cloaked) return TRUE;
        RECT wr{}, to, c; *q.moving = Target(h, *q.a, true, false, true, wr, to); if (!*q.moving && IsRectEmpty(&wr)) return TRUE;   // (empty: not one of ours to move)
        *q.fits = !Content(h, &c) || Fits(c, q.a->normal); q.h = h; return FALSE;
    }, (LPARAM)&q);
    return q.h;
}
// One that's in its place already doesn't look at the new space by itself. Only those that need it: others (Steam, EA) lose their own place by it.
static void LayOut(Edge e) { EnumWindows([](HWND h, LPARAM e) -> BOOL { RECT w; if (IsZoomed(h) && IsWindowVisible(h) && GetWindowRect(h, &w) && SticksOut(h, w, (Edge)e)) SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS | SWP_FRAMECHANGED); return TRUE; }, (LPARAM)e); }
// The windows riding along with the taskbar's slide. One that reaches the far side of the screen is moved whole, at its larger
// size, so its picture slides without being laid out again every frame; its size changes once, out of sight past that side.
struct Glide { HWND h; RECT home, from, to, last; bool whole; RECT seen; };   // last: asked for; seen: where it was when that was asked
static std::vector<Glide> gGlide; static double gGlideStart = 0; static bool gSettling = false;   // settling: only windows that were just snapped, not all of them with the bar
static RECT GlideAt(const Glide& g, Edge e, double k) {
    auto mix = [k](LONG a, LONG b) { return (LONG)std::lround(a + (b - a) * k); }; if (k >= 1) return g.to;
    RECT r = {mix(g.from.left, g.to.left), mix(g.from.top, g.to.top), mix(g.from.right, g.to.right), mix(g.from.bottom, g.to.bottom)};
    if (g.whole && e == Edge::Top) r.bottom = r.top + std::max(g.home.bottom - g.home.top, g.to.bottom - g.to.top);
    if (g.whole && e == Edge::Left) r.right = r.left + std::max(g.home.right - g.home.left, g.to.right - g.to.left);
    return r;
}
struct All { const Area* a; bool pinned, fixSnap; };
static void AddGlide(HWND h, const Area& a, const RECT& wr, const RECT& to) {
    bool whole = a.e == Edge::Top ? wr.bottom == to.bottom && wr.bottom >= a.normal.bottom - 24 : a.e == Edge::Left && wr.right == to.right && wr.right >= a.normal.right - 24;   // (at the bottom or on the right it would hide the title bar)
    for (auto& g : gGlide) if (g.h == h) return;
    gGlide.push_back({h, wr, wr, to, wr, whole, {}});
}
static BOOL CALLBACK AddGlide(HWND h, LPARAM l) { const All& q = *(const All*)l; RECT wr, to; if (Target(h, *q.a, q.pinned, q.fixSnap, true, wr, to)) AddGlide(h, *q.a, wr, to); return TRUE; }
static void StepGlide(double k, Edge e) {   // k: how far, 0..1
    for (auto& g : gGlide) {
        RECT r = GlideAt(g, e, k), w; bool z = IsZoomed(g.h); if ((EqualRect(&r, &g.last) && !(z && k >= 1)) || IsIconic(g.h) || !GetWindowRect(g.h, &w)) continue;
        if (z && k < 1 && SticksOut(g.h, w, e)) { g.from = r = g.to; g.whole = false; if (!EqualRect(&r, &g.last)) Move(g.h, r, true); g.last = r; continue; }   // its content doesn't come along: there at once
        if (k < 1 && EqualRect(&w, &g.seen)) continue;   // hasn't got to the last step yet: a slow app skips steps instead of falling behind
        g.last = r; g.seen = w; Move(g.h, r, z && SticksOut(g.h, w, e));
    }
    if (k >= 1) { gGlide.clear(); gSettling = false; }
}
// ready: only get set. The windows that will slide whole take their larger size now, past the screen's far side, so that the slide is
// nothing but moving. Called again when the slide starts.
static bool gReady = false;
static void StartGlide(double now, const Area& a, bool pinned, bool fixSnap, bool ready = false) {
    if (gSettling) StepGlide(1, a.e);
    gGlideStart = now;
    if (gReady && !pinned) gGlide.erase(std::remove_if(gGlide.begin(), gGlide.end(), [](const Glide& g) { RECT w; return !GetWindowRect(g.h, &w) || std::abs((int)(w.left - g.last.left)) > 24 || std::abs((int)(w.top - g.last.top)) > 24; }), gGlide.end());   // moved by hand meanwhile
    else if (!gGlide.empty()) { for (auto& g : gGlide) { std::swap(g.home, g.to); g.from = g.last; } gReady = false; return; }   // changed again half way: back the way they came
    gReady = ready; All all = {&a, pinned, fixSnap}; EnumWindows(AddGlide, (LPARAM)&all);
    if (ready) StepGlide(0, a.e);
}
static void SettleAll(const Area& a, bool pinned, bool fixSnap) { if (gSettling) StepGlide(1, a.e); gGlide.clear(); gReady = false; StartGlide(0, a, pinned, fixSnap); StepGlide(1, a.e); }   // at once
// Windows' own snap groups: it links the windows it snapped if the others are on their cells of the old area when one lands, and all of them stay
// there for a moment (80 ms was enough, 46 wasn't). Afterwards they can go up, the group stays. So once a dragged window gets to a place where it
// would snap, the ones snapped before go back to their cells, and nobody goes up until kHold after the drop or after Snap Assist, where the next one is picked.
static const int kHold = 300;   // ponytail: plenty here; more if a slower PC doesn't group them
static bool AtSnapSpot(POINT p, const RECT& mon) { return PtInRect(&mon, p) && (p.x < mon.left + 24 || p.x >= mon.right - 24 || p.y < mon.top + 8); }
static bool Arranged(HWND h) { typedef BOOL(WINAPI * F)(HWND); static F f = (F)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsWindowArranged"); return f && f(h); }
static void ToCells(const Area& a, HWND dragged) {
    struct Q { const Area* a; HWND dragged; } q = {&a, dragged};
    EnumWindows([](HWND h, LPARAM l) -> BOOL { const Q& q = *(const Q*)l; RECT wr, to; if (h != q.dragged && !IsZoomed(h) && Arranged(h) && Target(h, *q.a, true, true, true, wr, to)) Move(h, to); return TRUE; }, (LPARAM)&q);
}
struct Moved { ULONGLONG at; bool zoomed; };
// Which of the windows that moved may be put in their place now. busy: when something was last dragged, or picked in Snap Assist.
static std::vector<bool> Due(ULONGLONG now, ULONGLONG busy, bool pinned, const std::vector<Moved>& m) {
    std::vector<bool> due; bool go = false; for (auto& w : m) go |= !w.zoomed && now >= std::max(w.at, busy) + kHold;
    for (auto& w : m) due.push_back(w.zoomed || pinned ? now >= w.at + (pinned && w.zoomed ? 0 : 150) : go && now >= w.at + 100);   // (snapped ones: all at once)
    return due;
}
static void SettleMoved(const Area& a, bool pinned, bool fixSnap) {
    static ULONGLONG busy = 0; ULONGLONG now = NowMs();
    if (gSnapping && !pinned && fixSnap) { ToCells(a, gSnapping); busy = now; }
    gSnapping = nullptr;
    if (GetAsyncKeyState(VK_LBUTTON) & 0x8000) { busy = now; return; }   // a drag is still going on
    std::vector<HWND> ready; std::vector<Moved> m; EnterCriticalSection(&gPendCs);
    if (!gPending.empty()) {
        wchar_t c[40] = L""; GetClassNameW(GetForegroundWindow(), c, 40); if (!wcscmp(c, L"XamlExplorerHostIslandWindow")) busy = now;   // Snap Assist (and Alt+Tab and Task View)
        for (auto& p : gPending) m.push_back({p.second, IsZoomed(p.first) != 0});
        auto due = Due(now, busy, pinned, m); size_t k = 0; for (size_t i = 0; i < due.size(); i++) if (due[i]) ready.push_back(gPending[i].first); else gPending[k++] = gPending[i];
        gPending.resize(k);
    }
    LeaveCriticalSection(&gPendCs);
    for (HWND h : ready) {
        RECT wr, to; if (!IsWindow(h) || GetAncestor(h, GA_ROOT) != h || !Target(h, a, pinned, fixSnap, false, wr, to)) continue;
        if (pinned || IsZoomed(h)) Move(h, to); else { AddGlide(h, a, wr, to); gSettling = true; gGlideStart = NowF(); }
    }
}

// ---------------------------------------------------------------- double-click on empty taskbar space
// Empty = what's under the point is a plain pane: the taskbar's controls (Start, search, app buttons, tray icons and their
// parts) are buttons, text or images to UI Automation. (MinGW's headers lack the interfaces: only the three calls needed,
// declared here by their place in the interface.)
struct UElem : IUnknown { virtual void s3() = 0; virtual void s4() = 0; virtual void s5() = 0; virtual void s6() = 0; virtual void s7() = 0; virtual void s8() = 0; virtual void s9() = 0; virtual void s10() = 0; virtual void s11() = 0; virtual void s12() = 0;
    virtual void s13() = 0; virtual void s14() = 0; virtual void s15() = 0; virtual void s16() = 0; virtual void s17() = 0; virtual void s18() = 0; virtual void s19() = 0; virtual void s20() = 0; virtual HRESULT STDMETHODCALLTYPE ControlType(int* t) = 0; };
struct UAuto : IUnknown { virtual void s3() = 0; virtual void s4() = 0; virtual void s5() = 0; virtual void s6() = 0; virtual HRESULT STDMETHODCALLTYPE FromPoint(POINT p, UElem** e) = 0; };
static UAuto* gUia = nullptr;
static bool EmptySpot(POINT pt) {
    static const GUID clsid = {0xff48dba4, 0x60ef, 0x4201, {0xaa, 0x87, 0x54, 0x10, 0x3e, 0xef, 0x59, 0x4e}}, iid = {0x30cbe57d, 0xd9d0, 0x452a, {0xab, 0x13, 0x7a, 0xc5, 0xac, 0x48, 0x25, 0xee}};
    if (!gUia && FAILED(CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, iid, (void**)&gUia))) return false;
    UElem* e = nullptr; if (FAILED(gUia->FromPoint(pt, &e)) || !e) return false;
    int t = 0; bool empty = SUCCEEDED(e->ControlType(&t)) && t == 50033;   // UIA_PaneControlTypeId
    e->Release(); return empty;
}

// ---------------------------------------------------------------- the worker
static volatile LONG gStop = 0;
static double Ease(double t) { double u = 1 - t; return 1 - u * u; }   // (a steeper curve would creep through the last few px, one at a time)
// Waits for the next frame of the screen, whatever its rate: Windows 11's compositor clock (even steps, and a screen that slows down when
// idle is kept at full rate meanwhile), else the compositor's last frame.
static void NextFrame(bool moving) {
    typedef DWORD(WINAPI * Wait)(UINT, const HANDLE*, DWORD); typedef HRESULT(WINAPI * Boost)(BOOL); static HMODULE d = LoadLibraryW(L"dcomp.dll");
    static Wait wait = d ? (Wait)(void*)GetProcAddress(d, "DCompositionWaitForCompositorClock") : nullptr; static Boost boost = d ? (Boost)(void*)GetProcAddress(d, "DCompositionBoostCompositorClock") : nullptr; static bool boosted = false;
    if (boost && boosted != moving) { boost(moving); boosted = moving; }
    if (!moving) { Sleep(25); return; }
    if (wait && wait(0, nullptr, 50) == WAIT_OBJECT_0) return;
    if (FAILED(DwmFlush())) Sleep(8);
}

static void SyncBars(std::vector<Bar>& bars) {
    for (size_t i = 0; i < bars.size();) { if (!IsWindow(bars[i].tray)) bars.erase(bars.begin() + i); else i++; }
    auto add = [&](HWND h, bool primary) {
        if (!h) return;
        for (auto& b : bars) if (b.tray == h) return;
        RECT r; if (!GetWindowRect(h, &r) || IsRectEmpty(&r)) return; Bar b; b.tray = h; b.primary = primary; b.lastWanted = NowMs(); bars.push_back(b);
    };
    add(FindWindowW(L"Shell_TrayWnd", nullptr), true);
    for (HWND s = nullptr; (s = FindWindowExW(nullptr, s, L"Shell_SecondaryTrayWnd", nullptr));) add(s, false);
}
static HWND gCtl, gBack;
// What's right behind the taskbar, in a window of ours that slides with it; the taskbar shows it, and blurs it with everything else behind, as far
// as it is see-through itself. Not pinned: a dark tint. Pinned: the desktop, live, over whatever reaches under the bar. A maximized window always
// does, by the width of its border (Windows makes it that much larger than its space on every side), and so do the shadows of the others.
// ponytail: the main taskbar's only, one per screen if a second one ever needs it.
static void Back(const Bar& bar, Edge e, int hidden, bool pinned, bool desk, int percent) {
    static int alpha = 0, at = -1; static bool on = false, lit = false; static HWND under = nullptr, from = nullptr; static HTHUMBNAIL pic = nullptr; static RECT picAt{}; static double was = 0; const RECT& r = bar.rect;
    bool light = pinned && !hidden;
    if (light && !(pic && IsWindow(from))) { if (pic) DwmUnregisterThumbnail(pic); pic = nullptr; lit = false; from = FindWindowW(L"Progman", nullptr); if (!from || FAILED(DwmRegisterThumbnail(gBack, from, &pic))) pic = nullptr; }   // (again when Explorer restarted)
    light = light && pic;
    double now = NowF(); int want = light ? 255 : pinned || desk ? 0 : percent * 255 / 100, step = std::max(1, (int)((now - was) * 1.5)); was = now;
    if (pic && (light != lit || (light && !EqualRect(&picAt, &r)))) {
        RECT d; GetWindowRect(from, &d); DWM_THUMBNAIL_PROPERTIES p{}; p.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_VISIBLE; p.fVisible = light;
        p.rcSource = {r.left - d.left, r.top - d.top, r.right - d.left, r.bottom - d.top}; p.rcDestination = {0, 0, r.right - r.left, r.bottom - r.top}; DwmUpdateThumbnailProperties(pic, &p);
        if (lit && !light) { alpha = want; SetLayeredWindowAttributes(gBack, 0, (BYTE)alpha, LWA_ALPHA); }   // (no black flash)
        lit = light; picAt = r;
    }
    bool show = bar.p < 1 && (want || alpha); int a = !on ? want : alpha < want ? std::min(want, alpha + step) : std::max(want, alpha - step);   // (fades when pinned)
    if (!show || (!a && !want)) { if (on) { ShowWindowAsync(gBack, SW_HIDE); on = false; } alpha = 0; return; }
    if (a != alpha) { alpha = a; SetLayeredWindowAttributes(gBack, 0, (BYTE)a, LWA_ALPHA); }
    HWND above = GetWindow(gBack, GW_HWNDPREV); if (on && at == hidden && above == bar.tray && under == bar.tray) return;
    int x = r.left + (e == Edge::Left ? -hidden : e == Edge::Right ? hidden : 0), y = r.top + (e == Edge::Top ? -hidden : e == Edge::Bottom ? hidden : 0);
    SetWindowPos(gBack, bar.tray, x, y, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS | SWP_SHOWWINDOW); at = hidden; under = bar.tray; on = true;
}
// For Zones: the space windows have now, which Windows itself may only hear about a little later.
static void Publish(const RECT& r) { SetPropW(gCtl, L"WorkL", (HANDLE)(LONG_PTR)r.left); SetPropW(gCtl, L"WorkT", (HANDLE)(LONG_PTR)r.top); SetPropW(gCtl, L"WorkR", (HANDLE)(LONG_PTR)r.right); SetPropW(gCtl, L"WorkB", (HANDLE)(LONG_PTR)r.bottom); }
static DWORD IdleMs() { LASTINPUTINFO l{sizeof l}; return GetLastInputInfo(&l) ? GetTickCount() - l.dwTime : 0; }

static DWORD WINAPI Worker(LPVOID) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);   // (asleep nearly always; a slide mustn't stutter because the PC is busy)
    std::vector<Bar> bars; ULONGLONG lastMaint = 0, lastArea = 0, lastChange = 0, setStart = 0; int sets = 0, wasNormal = -1, looks = 0; HWND needs = nullptr; ULONGLONG lastFront = 0; bool havePrimary = false, truth = false; Area area{}; Cfg cfg = Get(); ULONGLONG lastCfg = 0;
    while (!gStop) {
        const double frame = NowF(); ULONGLONG now = (ULONGLONG)frame;   // one time for the bar and the windows: they move as one
        if (now - lastCfg >= 1000) { LoadCfg(); lastCfg = now; cfg = Get(); } else cfg = Get();
        if (bars.empty() || now - lastMaint >= 1000) { SyncBars(bars); lastMaint = now; }
        if (bars.empty()) { Sleep(250); continue; }
        if (truth && !cfg.pinned) {   // unpinned: maximized windows can't go up past the space Windows knows of, so that comes first
            truth = false; if (cfg.reclaim) { RECT w = area.full; SystemParametersInfoW(SPI_SETWORKAREA, FALSE, &w, 0); }
            for (auto& b : bars) if (b.sent) b.sent = NowF();
            continue;
        }
        POINT pt; GetCursorPos(&pt); bool lbutton = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0, keep = KeepOpen([&] { for (auto& b : bars) if (b.primary && !b.sent && PtInRect(&b.rect, pt)) return true; return false; }()), animating = false;

        for (auto& bar : bars) {
            RECT br; if (!GetWindowRect(bar.tray, &br) || IsRectEmpty(&br)) continue;
            MONITORINFO mi{sizeof mi}; if (!GetMonitorInfoW(MonitorFromWindow(bar.tray, MONITOR_DEFAULTTONEAREST), &mi)) continue;
            Edge e = DetectEdge(br, mi.rcMonitor); int size = (e == Edge::Top || e == Edge::Bottom) ? br.bottom - br.top : br.right - br.left, travel = size - cfg.peek; if (travel < 1) continue;
            bar.rect = br; bar.size = size;
            if (bar.primary) { area.bar = br; area.mon = mi.rcMonitor; area.e = e; havePrimary = true; }

            bool inZone = InEdgeStrip(pt, mi.rcMonitor, e, cfg.peek) && !(lbutton && !bar.shown), inBar = bar.shown && PtInRect(&br, pt);
            if (bar.sent && !PtInRect(&br, pt) && !InEdgeStrip(pt, mi.rcMonitor, e, cfg.peek)) bar.sent = 0;
            if (now - bar.deskAt >= 100) { bar.deskAt = now; bar.desk = cfg.desktop && OnDesktop(MonitorFromWindow(bar.tray, MONITOR_DEFAULTTONEAREST)); }
            bool wants = cfg.pinned || bar.desk || (!bar.sent && (inZone || inBar)) || (keep && bar.primary);
            if (wants) bar.lastWanted = now;
            if (wants && !bar.wantSince) bar.wantSince = now;
            if (!wants) bar.wantSince = 0;
            bool shown = bar.shown;
            if (!shown && wants && now - bar.wantSince >= (ULONGLONG)(cfg.pinned ? 0 : cfg.revealDelay)) shown = true;
            if (shown && !wants && (bar.sent ? frame - bar.sent >= 60 : now - bar.lastWanted >= (ULONGLONG)cfg.hideDelay)) shown = false;   // (60 ms: the windows get ready to go with it)
            double target = shown ? 0.0 : 1.0;
            if (shown && !bar.shown) Front(bar.tray);
            if (shown != bar.shown || target != bar.to) { bar.shown = shown; bar.from = bar.p; bar.to = target; bar.animStart = frame; }
            if (bar.p != bar.to) { animating = true; double t = (frame - bar.animStart) / cfg.slideMs; if (t > 1) t = 1; bar.p = bar.from + (bar.to - bar.from) * Ease(t); if (t >= 1) bar.p = bar.to; }

            int px = (int)std::lround(bar.p * travel); bool fully = bar.p >= 1.0;
            if (px != bar.appliedPx || now - bar.lastVerify >= 500) {   // on change, and now and then in case Explorer moved it back
                bar.lastVerify = now; bool stale = false;
                if (HWND b = Bridge(bar.tray)) if (px == bar.appliedPx) { RECT cr; GetWindowRect(b, &cr);
                    int off = e == Edge::Top ? br.top - cr.top : e == Edge::Bottom ? cr.top - br.top : e == Edge::Left ? br.left - cr.left : cr.left - br.left; stale = off != px; }
                if (px != bar.appliedPx || stale) ApplyOffset(bar, e, px, fully, cfg.peek);
            }
            if (fully != bar.hasRegion && px == bar.appliedPx) ApplyOffset(bar, e, px, fully, cfg.peek);
            if (bar.primary) Back(bar, e, px, cfg.pinned, bar.desk, cfg.back);
        }

        // a double-click on empty taskbar space pins / unpins
        if (InterlockedExchange(&gDblAt, 0) && cfg.dblPin) {
            POINT d = {gDblX, gDblY};
            for (auto& bar : bars) if (PtInRect(&bar.rect, d) && bar.p < 0.01 && EmptySpot(d)) { SetPinned(!cfg.pinned); cfg = Get(); for (auto& b : bars) b.sent = cfg.pinned ? 0 : frame; break; }
        }

        // the taskbar's space: the windows' while the bar hides, the bar's while it is pinned (see the top of this file)
        if (havePrimary) {
            RECT wa{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
            bool shown = false, leaving = false; for (auto& b : bars) if (b.primary) { shown = b.shown; leaving = shown && !b.wantSince; }   // leaving: nobody is at the bar, it hides in a moment
            bool normal = cfg.pinned || !cfg.reclaim || (wasNormal != 0 && shown);   // unpinned: windows stay until the bar goes, and go with it
            area.full = WithEdge(wa, area.bar, area.mon, area.e, true); area.normal = WithEdge(wa, area.bar, area.mon, area.e, false); const RECT& space = normal ? area.normal : area.full; const RECT& want = cfg.reclaim && !truth ? area.full : area.normal;   // (Windows is told "all of it" even while pinned, as long as moving the windows does: see the top of this file)
            static RECT told{}; if (!EqualRect(&told, &space)) { told = space; Publish(space); }
            if (wasNormal != (int)normal) { wasNormal = normal; lastChange = now; StartGlide(frame, area, normal, cfg.fixSnap); }
            else if (gReady && cfg.pinned) StartGlide(frame, area, true, cfg.fixSnap);   // pinned again before it went
            else if (normal && !cfg.pinned && cfg.reclaim && leaving && !gReady && gGlide.empty()) StartGlide(frame, area, false, cfg.fixSnap, true);
            static bool cells = false; HWND dragged = gDrag;
            if (!dragged || !lbutton) cells = false;
            else if (!cells && !normal && cfg.fixSnap && gGlide.empty() && AtSnapSpot(pt, area.mon)) { cells = true; ToCells(area, dragged); }
            if (gReady) {}   // set, waiting for the bar
            else if (!gGlide.empty()) { animating = true; double t = (frame - gGlideStart + (normal ? 0 : 8)) / cfg.slideMs;   // (going up they lead by a frame, hidden behind the bar: no gap ever opens)
                StepGlide(t >= 1 ? 1 : Ease(t), area.e); }
            else {
                SettleMoved(area, normal, cfg.fixSnap); if (!gGlide.empty()) animating = true;
                if (cfg.pinned && !lbutton && now - lastFront >= 100 && (!truth || IdleMs() >= 3000)) {
                    lastFront = now; bool fits = true, moving = false; HWND h = FrontMax(area, &fits, &moving);
                    if (truth) truth = h == needs;   // it's no longer the one in front: back, now that nobody notices the pause, and the next unpinning has none
                    else if (EqualRect(&wa, &area.normal) || !h || fits) looks = 0;
                    else if (!moving || (looks = h == needs ? looks + 1 : 0) >= 3) {   // (a few looks: a window needs a moment to move)
                        truth = true; looks = 0; RECT w = area.normal; SystemParametersInfoW(SPI_SETWORKAREA, TRUE, &w, 0); LayOut(area.e); lastArea = NowMs();
                    }
                    needs = h;
                }
            }
            if (!EqualRect(&wa, &want) && now - lastArea >= 1000 && now - lastChange >= 3000 && IdleMs() >= 3000) {
                lastArea = now; if (now - setStart > 60000) { setStart = now; sets = 0; }
                if (++sets <= 3) { RECT w = want; SystemParametersInfoW(SPI_SETWORKAREA, truth, &w, 0); SettleAll(area, normal, cfg.fixSnap); }   // (something else may keep changing it: not forever)
            }
        }
        NextFrame(animating);
    }
    for (auto& b : bars) RestoreBar(b);   // leaving: put everything back
    if (havePrimary) { RECT wa{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0); if (!EqualRect(&wa, &area.normal)) { RECT w = area.normal; SystemParametersInfoW(SPI_SETWORKAREA, TRUE, &w, 0); } SettleAll(area, true, cfg.fixSnap); LayOut(area.e); }
    if (gUia) gUia->Release();
    CoUninitialize(); return 0;
}

// ---------------------------------------------------------------- program
static HANDLE gWork;
static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_APP_TOGGLE) { SetPinned(!Get().pinned); return 0; }
    if (m == WM_APP_SNAPPING) { gSnapping = (HWND)w; return 0; }
    if (m == WM_CLOSE) { InterlockedExchange(&gStop, 1); WaitForSingleObject(gWork, 5000); DestroyWindow(h); return 0; }   // the worker puts the taskbar back; only then is this "not running"
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(h, m, w, l);
}
static int SelfTest() {
    int bad = 0; auto ok = [&](const char* n, bool v) { printf("%s  %s\n", v ? "pass" : "FAIL", n); if (!v) bad++; };
    RECT mon = {0, 0, 1920, 1080}, bar = {0, 0, 1920, 40}, stale = WithEdge(mon, bar, mon, Edge::Top, false), full = mon, o{};
    WNDCLASSW wc{}; wc.lpszClassName = L"TaskbarAutohideStubborn"; wc.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT { if (m == WM_WINDOWPOSCHANGING) { ((WINDOWPOS*)l)->y = 0; return 0; } return DefWindowProcW(h, m, w, l); }; RegisterClassW(&wc);
    HWND st = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW | WS_MAXIMIZE, 0, 0, 800, 600, nullptr, nullptr, nullptr, nullptr); RECT sr{}; Move(st, {0, 40, 800, 600}); GetWindowRect(st, &sr); ok("a maximized window that puts itself back (Chrome) is moved all the same", sr.top == 40); DestroyWindow(st);   // (never shown)
    { HWND w = (HWND)1; bool quick = true; for (int i = 0; i < 8; i++) quick = quick && Again(w, 10000 + i * 300); ok("maximized again and again: moved every time", quick); ok("one that puts itself back at once is let be after three goes", Again(w, 20000) && Again(w, 20020) && Again(w, 20040) && !Again(w, 20060)); }
    { auto mk = [](DWORD ex) { return CreateWindowExW(ex, L"Static", L"", WS_POPUP, 0, 0, 9, 9, nullptr, nullptr, nullptr, nullptr); }; auto over = [](HWND a, HWND b) { for (HWND x = GetWindow(a, GW_HWNDNEXT); x; x = GetWindow(x, GW_HWNDNEXT)) if (x == b) return true; return false; };   // (never shown)
      HWND t = mk(WS_EX_TOPMOST), w = mk(WS_EX_TOPMOST), low = mk(0); SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); bool was = over(w, t); Front(t); ok("the bar comes out in front of a window that is always on top", was && over(t, w));
      Front(low); ok("a bar Windows put behind a full-screen app stays there", !(GetWindowLongPtrW(low, GWL_EXSTYLE) & WS_EX_TOPMOST) && over(w, low)); DestroyWindow(t); DestroyWindow(w); DestroyWindow(low); }
    ok("a top bar is found at the top", DetectEdge(bar, mon) == Edge::Top); ok("a bottom bar at the bottom", DetectEdge(RECT{0, 1040, 1920, 1080}, mon) == Edge::Bottom);
    ok("a bar on the left is found", DetectEdge(RECT{0, 0, 60, 1080}, mon) == Edge::Left);
    ok("the old work area starts under the bar", stale.top == 40 && stale.bottom == 1080);
    ok("the edge strip is 2 px", InEdgeStrip(POINT{500, 1}, mon, Edge::Top, 2) && !InEdgeStrip(POINT{500, 2}, mon, Edge::Top, 2));
    ok("a left half snapped in the old area moves to full height", MapSnapCell(stale, full, RECT{0, 40, 960, 1080}, &o) && o.left == 0 && o.top == 0 && o.right == 960 && o.bottom == 1080);
    ok("a top-left quarter keeps its half-way line in the middle of the full area", MapSnapCell(stale, full, RECT{0, 40, 960, 560}, &o) && o.top == 0 && o.bottom == 540);
    ok("a bottom-right quarter too", MapSnapCell(stale, full, RECT{960, 560, 1920, 1080}, &o) && o.top == 540 && o.bottom == 1080);
    ok("a third snaps", MapSnapCell(stale, full, RECT{0, 40, 640, 1080}, &o) && o.right == 640 && o.top == 0);
    ok("a window that isn't on a cell is left alone", !MapSnapCell(stale, full, RECT{100, 100, 700, 600}, &o));
    ok("the whole old area is not a snap", !MapSnapCell(stale, full, RECT{0, 40, 1920, 1080}, &o));
    ok("a window already on the new cell is left alone", !MapSnapCell(stale, full, RECT{0, 0, 960, 1080}, &o));
    RECT back = WithEdge(mon, bar, mon, Edge::Top, false); ok("the space goes back under the bar", back.top == 40);
    RECT dock = {0, 40, 1920, 1000}, d2 = WithEdge(dock, bar, mon, Edge::Top, true); ok("a dock's own space at the bottom is kept", d2.top == 0 && d2.bottom == 1000);
    RECT mx = MaxRect(RECT{-8, -8, 1928, 1088}, stale, mon, Edge::Top); ok("a maximized window fits under the pinned bar", mx.top == 32 && mx.left == -8 && mx.bottom == 1088);
    mx = MaxRect(mx, full, mon, Edge::Top); ok("and gets the full height back", mx.top == -8 && mx.bottom == 1088);
    mx = MaxRect(RECT{-8, 32, 1928, 1128}, stale, mon, Edge::Top); ok("one restored from minimized doesn't hang off the bottom of the screen", mx.top == 32 && mx.bottom == 1088);
    ok("content above its own window is noticed (Epic)", SticksOut(RECT{0, 0, 1920, 1080}, RECT{-8, 32, 1928, 1088}, Edge::Top) && !SticksOut(RECT{0, 40, 1920, 1080}, RECT{-8, 32, 1928, 1088}, Edge::Top) && SticksOut(RECT{0, 0, 1920, 1080}, RECT{-8, -8, 1928, 1048}, Edge::Bottom));
    ok("content beside the bar fits, content reaching under it or off the screen doesn't (Epic, EA, Steam)", Fits(RECT{0, 40, 1920, 1080}, stale) && Fits(RECT{0, 70, 1920, 1080}, stale) && !Fits(RECT{0, 0, 1920, 1080}, stale) && !Fits(RECT{0, 32, 1920, 1080}, stale) && !Fits(RECT{-8, 32, 1928, 1088}, stale));
    ok("dragged to a side or the top edge, a window would snap", AtSnapSpot({0, 560}, full) && AtSnapSpot({1919, 560}, full) && AtSnapSpot({900, 3}, full) && !AtSnapSpot({900, 20}, full) && !AtSnapSpot({-5, 560}, full));
    { auto d = Due(1000, 650, false, {{600, false}, {695, false}}); ok("two snapped windows go up together, a while after the drop", d[0] && d[1]); d = Due(900, 650, false, {{600, false}, {665, false}}); ok("not sooner: Windows groups them first", !d[0] && !d[1]);
      d = Due(1000, 990, false, {{100, false}, {800, true}}); ok("Snap Assist holds up the snapped ones, not a maximized one", !d[0] && d[1]); d = Due(1000, 990, true, {{840, false}, {1000, true}}); ok("a pinned bar doesn't wait for it", d[0] && d[1]);
      d = Due(1000, 0, false, {{1005, false}, {1005, true}}); ok("one that moved just now isn't due", !d[0] && !d[1]); }
    ok("a pinned bar turns a full-height half into one under the bar", MapSnapCell(full, stale, RECT{0, 0, 960, 1080}, &o) && o.top == 40 && o.bottom == 1080);
    ok("a Terminal half that misses the middle by 6 px grows too", !MapSnapCell(stale, full, RECT{0, 40, 966, 1080}, &o) && Stretch(stale, full, Edge::Top, RECT{0, 40, 966, 1080}, true, &o) && o.top == 0 && o.right == 966 && o.bottom == 1080);
    ok("any window under the bar grows when it is unpinned", Stretch(stale, full, Edge::Top, RECT{300, 40, 1000, 500}, false, &o) && o.top == 0 && o.bottom == 500);
    ok("a free window moved by hand is left alone", !Stretch(stale, full, Edge::Top, RECT{300, 40, 1000, 500}, true, &o) && !Stretch(stale, full, Edge::Top, RECT{0, 200, 700, 900}, false, &o));
    { Glide g = {nullptr, {0, 40, 960, 1080}, {0, 40, 960, 1080}, {0, 0, 960, 1080}, {}, true, {}}; RECT a0 = GlideAt(g, Edge::Top, 0), a1 = GlideAt(g, Edge::Top, .5), a2 = GlideAt(g, Edge::Top, 1);
      ok("a half slides up whole, already at its new height", a0.top == 40 && a0.bottom == 1120 && a1.top == 20 && a1.bottom == 1100 && a2.top == 0 && a2.bottom == 1080);
      std::swap(g.home, g.to); g.from = a1; RECT b0 = GlideAt(g, Edge::Top, 0), b1 = GlideAt(g, Edge::Top, 1); ok("turned round half way it goes on from where it is", EqualRect(&b0, &a1) && b1.top == 40 && b1.bottom == 1080);
      g = {nullptr, {0, 0, 700, 600}, {0, 0, 700, 600}, {0, 40, 700, 600}, {}, false, {}}; a1 = GlideAt(g, Edge::Top, .5); ok("one that ends mid-screen keeps its bottom edge still", a1.top == 20 && a1.bottom == 600); }
    fflush(stdout); return bad;
}
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int) {
    int argc; wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc); std::wstring a = argc > 1 ? argv[1] : L"";
    InitializeCriticalSection(&gCs); InitializeCriticalSection(&gPendCs);
    if (a == L"--selftest") { return SelfTest(); }
    HWND other = FindWindowW(L"TaskbarAutohideCtl", nullptr);
    if (a == L"--quit") {   // waits: an installer replaces this file next
        if (other) { DWORD pid; GetWindowThreadProcessId(other, &pid); HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid); PostMessageW(other, WM_CLOSE, 0, 0); if (p) WaitForSingleObject(p, 8000); }
        return 0; }
    if (a == L"--toggle") { if (other) PostMessageW(other, WM_APP_TOGGLE, 0, 0); return 0; }
    CreateMutexW(nullptr, TRUE, L"Local\\TaskbarAutohide"); if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    typedef BOOL(WINAPI * SDA)(HANDLE); if (auto f = (SDA)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")) f((HANDLE)-4);
    // no efficiency mode: Windows gives it to programs without a window, on slow cores, and the slide would drop frames
    struct { ULONG version, control, state; } pt = {1, 1, 0}; typedef BOOL(WINAPI * SPI)(HANDLE, int, void*, DWORD); if (auto f = (SPI)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetProcessInformation")) f(GetCurrentProcess(), 4 /* ProcessPowerThrottling */, &pt, sizeof pt);
    LoadCfg();
    WNDCLASSW wc{}; wc.hInstance = hi; wc.lpfnWndProc = Proc; wc.lpszClassName = L"TaskbarAutohideCtl"; RegisterClassW(&wc);
    gCtl = CreateWindowExW(WS_EX_TOOLWINDOW, L"TaskbarAutohideCtl", L"TaskbarAutohide", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, hi, nullptr);
    WNDCLASSW bc{}; bc.hInstance = hi; bc.lpfnWndProc = DefWindowProcW; bc.lpszClassName = L"TaskbarAutohideBack"; bc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH); RegisterClassW(&bc);
    gBack = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT, L"TaskbarAutohideBack", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, hi, nullptr); SetLayeredWindowAttributes(gBack, 0, 0, LWA_ALPHA);
    HANDLE hook = CreateThread(nullptr, 0, HookThread, nullptr, 0, nullptr); gWork = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    InterlockedExchange(&gStop, 1); if (gHookThread) PostThreadMessageW(gHookThread, WM_QUIT, 0, 0);
    WaitForSingleObject(gWork, 5000); WaitForSingleObject(hook, 2000);
    return 0;
}

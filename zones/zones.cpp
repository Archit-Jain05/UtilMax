// Zones: your own snap layouts, in place of Windows' snapping.
//   Ctrl+Alt+1..9      put the window you're in into zone 1..9 of the chosen layout, on the screen it is on
//   Win+Arrows         move the window between your zones (Windows' own Win+Arrow snapping is switched off while this runs):
//                      Left/Right/Up/Down go to the next zone that way; with none there, Up maximizes and Down minimizes (or restores a maximized window)
// Windows put in zones form a group by themselves: drag the edge between two and the neighbours follow, and clicking one
// brings the others up behind it. Dragging a window away from its zone takes it out of the group.
// One exe, nothing else needed. Works on its own; UtilMax only starts and stops it.
//
//   Zones.exe            wait for the keys
//   Zones.exe --quit     close the waiting copy
//   Zones.exe --selftest checks
//
// Zones use the screen's real work area, so with the taskbar hidden by TaskbarAutohide they run the full height.
// Settings: HKCU\Software\Zones: Layout (0 halves, 1 thirds, 2 centre wide 25/50/25, 3 sidebar 30/70, 4 grid 2x2, 5 custom),
// Custom ("x1,y1,x2,y2;..." in percent of the work area, at most 9 zones), Gap (px between windows, default 0).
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

static const wchar_t* kKey = L"Software\\Zones"; static HWND gCtl;
struct Zone { int x1, y1, x2, y2; };   // percent of the work area

static std::vector<Zone> Preset(int n) {
    switch (n) {
    case 1: return {{0, 0, 33, 100}, {33, 0, 67, 100}, {67, 0, 100, 100}};
    case 2: return {{0, 0, 25, 100}, {25, 0, 75, 100}, {75, 0, 100, 100}};
    case 3: return {{0, 0, 30, 100}, {30, 0, 100, 100}};
    case 4: return {{0, 0, 50, 50}, {50, 0, 100, 50}, {0, 50, 50, 100}, {50, 50, 100, 100}};
    default: return {{0, 0, 50, 100}, {50, 0, 100, 100}};
    }
}
static std::vector<Zone> Parse(const std::wstring& s) {
    std::vector<Zone> z; size_t i = 0;
    while (i < s.size() && z.size() < 9) {
        int v[4], k = 0, used = 0; const wchar_t* p = s.c_str() + i; wchar_t* e;
        for (; k < 4; k++) { v[k] = (int)wcstol(p, &e, 10); if (e == p) break; p = e; if (k < 3) { if (*p != L',') { k++; break; } p++; } }
        if (k == 4 && v[0] >= 0 && v[1] >= 0 && v[2] <= 100 && v[3] <= 100 && v[0] < v[2] && v[1] < v[3]) z.push_back({v[0], v[1], v[2], v[3]});
        used = (int)(p - (s.c_str() + i)); i += used; while (i < s.size() && s[i] != L';') i++; if (i < s.size()) i++;
    }
    return z;
}
static RECT Place(const RECT& wa, const Zone& z, int gap) {
    int w = wa.right - wa.left, h = wa.bottom - wa.top; RECT r = {wa.left + w * z.x1 / 100, wa.top + h * z.y1 / 100, wa.left + w * z.x2 / 100, wa.top + h * z.y2 / 100};
    r.left += z.x1 > 0 ? gap / 2 : gap; r.right -= z.x2 < 100 ? gap / 2 : gap; r.top += z.y1 > 0 ? gap / 2 : gap; r.bottom -= z.y2 < 100 ? gap / 2 : gap; return r;
}
static DWORD Dw(const wchar_t* n, DWORD d) { DWORD v, s = 4; return !RegGetValueW(HKEY_CURRENT_USER, kKey, n, RRF_RT_REG_DWORD, nullptr, &v, &s) ? v : d; }
static std::vector<Zone> Layout() {
    DWORD n = Dw(L"Layout", 0);
    if (n == 5) { wchar_t b[512] = L""; DWORD s = sizeof b; RegGetValueW(HKEY_CURRENT_USER, kKey, L"Custom", RRF_RT_REG_SZ, nullptr, b, &s); auto z = Parse(b); if (!z.empty()) return z; }
    return Preset(n > 4 ? 0 : (int)n);
}

// ---- the group
struct Slot { HWND h; RECT vb; };
static std::vector<Slot> gSlots;
static bool Vis(HWND h, RECT* vb) { return IsWindow(h) && DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, vb, sizeof *vb) == S_OK; }
static void Forget(HWND h) { for (size_t i = 0; i < gSlots.size(); i++) if (gSlots[i].h == h) { gSlots.erase(gSlots.begin() + i); return; } }
static Slot* SlotOf(HWND h) { for (auto& s : gSlots) if (s.h == h) return &s; return nullptr; }
static void SetVisible(HWND h, const RECT& t) {   // visible frame -> t (the invisible resize borders stay outside)
    RECT wr, vb; if (!GetWindowRect(h, &wr) || !Vis(h, &vb)) return;
    SetWindowPos(h, nullptr, t.left + (wr.left - vb.left), t.top + (wr.top - vb.top), (t.right - t.left) + (wr.right - wr.left) - (vb.right - vb.left), (t.bottom - t.top) + (wr.bottom - wr.top) - (vb.bottom - vb.top), SWP_NOZORDER | SWP_NOACTIVATE);
}
static bool Near(LONG a, LONG b, int tol = 8) { return std::abs((int)(a - b)) <= tol; }
static bool Overlap(LONG a1, LONG a2, LONG b1, LONG b2) { return std::min(a2, b2) - std::max(a1, b1) > 20; }
// The window `moved` was resized from `o` to `n` by hand: windows that touched it follow the edge, gap kept.
static void FollowEdges(HWND moved, const RECT& o, const RECT& n) {
    for (auto& s : gSlots) {
        if (s.h == moved || IsIconic(s.h) || MonitorFromWindow(s.h, MONITOR_DEFAULTTONEAREST) != MonitorFromWindow(moved, MONITOR_DEFAULTTONEAREST)) continue;
        RECT v; if (!Vis(s.h, &v)) continue; RECT t = v; bool ch = false; int g = (int)Dw(L"Gap", 0) + 8;
        if (n.right != o.right && v.left >= o.right - 8 && v.left - o.right <= g && Overlap(o.top, o.bottom, v.top, v.bottom)) { t.left = n.right + (v.left - o.right); ch = true; }
        if (n.left != o.left && v.right <= o.left + 8 && o.left - v.right <= g && Overlap(o.top, o.bottom, v.top, v.bottom)) { t.right = n.left - (o.left - v.right); ch = true; }
        if (n.bottom != o.bottom && v.top >= o.bottom - 8 && v.top - o.bottom <= g && Overlap(o.left, o.right, v.left, v.right)) { t.top = n.bottom + (v.top - o.bottom); ch = true; }
        if (n.top != o.top && v.bottom <= o.top + 8 && o.top - v.bottom <= g && Overlap(o.left, o.right, v.left, v.right)) { t.bottom = n.top - (o.top - v.bottom); ch = true; }
        if (ch && t.right - t.left > 100 && t.bottom - t.top > 60) { SetVisible(s.h, t); Vis(s.h, &s.vb); }
    }
}
// Where to go from zone `cur` (-1: none) with an arrow: the nearest zone centre that way, or -1.
static int Step(const std::vector<RECT>& z, int cur, int dir) {   // dir 0 left, 1 right, 2 up, 3 down
    if (cur < 0) { int best = -1; for (int i = 0; i < (int)z.size(); i++) if (dir < 2 && (best < 0 || (dir == 0 ? z[i].left < z[best].left : z[i].left > z[best].left))) best = i; return best; }
    double cx = (z[cur].left + z[cur].right) / 2.0, cy = (z[cur].top + z[cur].bottom) / 2.0, bd = 1e18; int best = -1;
    for (int i = 0; i < (int)z.size(); i++) {
        if (i == cur) continue; double x = (z[i].left + z[i].right) / 2.0 - cx, y = (z[i].top + z[i].bottom) / 2.0 - cy;
        bool ok = dir == 0 ? x < -5 : dir == 1 ? x > 5 : dir == 2 ? y < -5 : y > 5; if (!ok) continue;
        double d = dir < 2 ? std::fabs(x) + 3 * std::fabs(y) : std::fabs(y) + 3 * std::fabs(x); if (d < bd) { bd = d; best = i; }
    }
    return best;
}
static bool WorkOf(HWND h, RECT* r) {   // the space windows have on this window's screen; TaskbarAutohide knows it sooner than Windows does
    MONITORINFO mi{sizeof mi}; if (!GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) return false;
    *r = mi.rcWork; HWND t = mi.dwFlags & MONITORINFOF_PRIMARY ? FindWindowW(L"TaskbarAutohideCtl", nullptr) : nullptr;
    if (t && GetPropW(t, L"WorkB")) *r = {(LONG)(LONG_PTR)GetPropW(t, L"WorkL"), (LONG)(LONG_PTR)GetPropW(t, L"WorkT"), (LONG)(LONG_PTR)GetPropW(t, L"WorkR"), (LONG)(LONG_PTR)GetPropW(t, L"WorkB")};
    return true;
}
static std::vector<RECT> ZoneRects(HWND h) {   // on the window's screen
    std::vector<RECT> r; RECT wa; if (!WorkOf(h, &wa)) return r;
    for (auto& q : Layout()) r.push_back(Place(wa, q, (int)Dw(L"Gap", 0)));
    return r;
}
static int ZoneAt(const std::vector<RECT>& z, const RECT& v) { for (int i = 0; i < (int)z.size(); i++) if (Near(v.left, z[i].left) && Near(v.top, z[i].top) && Near(v.right, z[i].right) && Near(v.bottom, z[i].bottom)) return i; return -1; }
static bool Same(const RECT& a, const RECT& b) { return Near(a.left, b.left) && Near(a.top, b.top) && Near(a.right, b.right) && Near(a.bottom, b.bottom); }
static void Join(HWND h) {   // into the group, in place of a window that had the same spot
    RECT v; if (!Vis(h, &v)) return;
    for (size_t i = 0; i < gSlots.size();) { if (gSlots[i].h == h || Same(gSlots[i].vb, v)) gSlots.erase(gSlots.begin() + i); else i++; }
    gSlots.push_back({h, v});
}
static HWND Target() {
    HWND h = GetForegroundWindow(); if (!h) return nullptr; h = GetAncestor(h, GA_ROOT);
    wchar_t cls[64] = L""; GetClassNameW(h, cls, 64); if (!wcsncmp(cls, L"Shell_", 6) || !wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW")) return nullptr;
    return h;
}
static void Snap(int idx);
static void Arrow(int dir) {
    HWND h = Target(); if (!h) return; auto zr = ZoneRects(h); RECT vb; int cur = !IsZoomed(h) && !IsIconic(h) && Vis(h, &vb) ? ZoneAt(zr, vb) : -1;
    if (IsZoomed(h)) { if (dir == 3) ShowWindow(h, SW_RESTORE); else if (dir < 2) { int n = Step(zr, -1, dir); if (n >= 0) Snap(n); } return; }
    int n = Step(zr, cur, dir);
    if (n >= 0) { Snap(n); return; }
    if (dir == 2 && (GetWindowLongPtrW(h, GWL_STYLE) & WS_MAXIMIZEBOX)) { Forget(h); ShowWindow(h, SW_MAXIMIZE); }
    else if (dir == 3) { Forget(h); ShowWindow(h, SW_MINIMIZE); }
}

static void Snap(int idx) {
    HWND h = Target(); if (!h || !(GetWindowLongPtrW(h, GWL_STYLE) & WS_THICKFRAME)) return;   // can't be resized
    auto z = ZoneRects(h); if (idx < 0 || idx >= (int)z.size()) return;
    if (IsZoomed(h) || IsIconic(h)) ShowWindow(h, SW_RESTORE);
    SetVisible(h, z[idx]);
    Join(h);
}

// ---- hooks
static void CALLBACK WinEvent(HWINEVENTHOOK, DWORD ev, HWND h, LONG idObject, LONG, DWORD, DWORD) {
    if (idObject != OBJID_WINDOW || !h) return;
    for (size_t i = 0; i < gSlots.size();) { if (!IsWindow(gSlots[i].h) || IsZoomed(gSlots[i].h)) gSlots.erase(gSlots.begin() + i); else i++; }
    Slot* s = SlotOf(h);
    if (!s) { if (ev == EVENT_SYSTEM_MOVESIZEEND) SetTimer(gCtl, (UINT_PTR)h, 600, nullptr); return; }   // dragged by hand: a member if it ends up on a zone
    if (ev == EVENT_SYSTEM_MOVESIZESTART) { Vis(h, &s->vb); return; }   // (pinning the taskbar may have moved it since)
    if (ev == EVENT_SYSTEM_MOVESIZEEND) {
        RECT n, o = s->vb; if (!Vis(h, &n)) return;
        if (std::abs((n.right - n.left) - (o.right - o.left)) <= 2 && std::abs((n.bottom - n.top) - (o.bottom - o.top)) <= 2) { if (!Near(n.left, o.left, 2) || !Near(n.top, o.top, 2)) { Forget(h); SetTimer(gCtl, (UINT_PTR)h, 600, nullptr); } return; }   // moved away: out of the group
        s->vb = n; FollowEdges(h, o, n);
    } else if (ev == EVENT_SYSTEM_FOREGROUND) {   // the others come up right behind it
        if (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) return;
        HMONITOR mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
        for (auto& o : gSlots) if (o.h != h && !IsIconic(o.h) && MonitorFromWindow(o.h, MONITOR_DEFAULTTONEAREST) == mon) SetWindowPos(o.h, h, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}
// Win+Arrows: taken here, so Windows' own snapping never sees them. Pressing Win alone still opens Start, so a key nobody uses
// is slipped in to say "Win was used for something".
static LRESULT CALLBACK KeyLL(int code, WPARAM w, LPARAM l) {
    const KBDLLHOOKSTRUCT* k = (const KBDLLHOOKSTRUCT*)l; static bool eaten[4];
    if (code == HC_ACTION && k->vkCode >= VK_LEFT && k->vkCode <= VK_DOWN) {
        int d = k->vkCode == VK_LEFT ? 0 : k->vkCode == VK_RIGHT ? 1 : k->vkCode == VK_UP ? 2 : 3; bool down = w == WM_KEYDOWN || w == WM_SYSKEYDOWN;
        bool win = (GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000, other = (GetAsyncKeyState(VK_SHIFT) | GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_MENU)) & 0x8000;
        if (down && win && !other && Target()) {
            INPUT in[2] = {}; in[0].type = in[1].type = INPUT_KEYBOARD; in[0].ki.wVk = in[1].ki.wVk = 0xE8; in[1].ki.dwFlags = KEYEVENTF_KEYUP; SendInput(2, in, sizeof(INPUT));
            if (!eaten[d]) PostMessageW(gCtl, WM_APP + 1, d, 0);   // not in here: a hung window would hold up the keyboard
            eaten[d] = true; return 1;   // (held down: once)
        }
        if (!down && eaten[d]) { eaten[d] = false; return 1; }
    }
    return CallNextHookEx(nullptr, code, w, l);
}

static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_APP + 1) { Arrow((int)w); return 0; }
    if (m == WM_TIMER) { KillTimer(h, w); HWND t = (HWND)w; RECT v; if (Vis(t, &v) && !IsZoomed(t) && !IsIconic(t) && ZoneAt(ZoneRects(t), v) >= 0) Join(t); return 0; }
    if (m == WM_HOTKEY) { Snap((int)w - 1); return 0; }
    if (m == WM_CLOSE) { DestroyWindow(h); return 0; }
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(h, m, w, l);
}
static int SelfTest() {   // (checks the arithmetic; nothing on the screen is touched)
    int bad = 0; auto ok = [&](const char* n, bool v) { printf("%s  %s\n", v ? "pass" : "FAIL", n); if (!v) bad++; };
    auto z = Parse(L"0,0,50,100;50,0,100,50;50,50,100,100"); ok("a custom layout is read", z.size() == 3 && z[1].x1 == 50 && z[1].y2 == 50);
    ok("junk and impossible zones are dropped", Parse(L"nonsense;10,10,5,50;0,0,100,100").size() == 1 && Parse(L"0,0,101,100").empty() && Parse(L"").empty());
    RECT wa = {0, 0, 1920, 1080}; RECT r = Place(wa, {50, 0, 100, 100}, 0); ok("the right half", r.left == 960 && r.right == 1920 && r.top == 0 && r.bottom == 1080);
    r = Place(wa, {0, 0, 50, 50}, 10); ok("a gap is split between neighbours", r.left == 10 && r.right == 955 && r.top == 10 && r.bottom == 535);
    std::vector<RECT> q = {{0, 0, 960, 1080}, {960, 0, 1920, 540}, {960, 540, 1920, 1080}};
    ok("right from the left zone goes to the nearest on the right", Step(q, 0, 1) == 1 || Step(q, 0, 1) == 2);
    ok("down in the top-right goes to the bottom-right", Step(q, 1, 3) == 2); ok("up in the top-right has nowhere to go", Step(q, 1, 2) == -1);
    ok("left from the right goes back", Step(q, 2, 0) == 0); ok("from no zone, left goes to the leftmost", Step(q, -1, 0) == 0 && Step(q, -1, 1) != 0);
    ok("every preset has zones inside the screen", [] { for (int i = 0; i < 5; i++) for (auto& q : Preset(i)) if (q.x1 < 0 || q.x2 > 100 || q.x1 >= q.x2 || q.y1 >= q.y2) return false; return true; }());
    return bad;
}
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int) {
    int argc; wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc); std::wstring a = argc > 1 ? argv[1] : L"";
    if (a == L"--selftest") return SelfTest();
    HWND other = FindWindowW(L"ZonesCtl", nullptr);
    if (a == L"--quit") { if (other) { DWORD pid; GetWindowThreadProcessId(other, &pid); HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid); PostMessageW(other, WM_CLOSE, 0, 0); if (p) WaitForSingleObject(p, 5000); } return 0; }
    CreateMutexW(nullptr, TRUE, L"Local\\Zones"); if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    typedef BOOL(WINAPI * SDA)(HANDLE); if (auto f = (SDA)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")) f((HANDLE)-4);
    WNDCLASSW wc{}; wc.hInstance = hi; wc.lpfnWndProc = Proc; wc.lpszClassName = L"ZonesCtl"; RegisterClassW(&wc);
    HWND w = CreateWindowExW(WS_EX_TOOLWINDOW, L"ZonesCtl", L"Zones", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, hi, nullptr);
    gCtl = w; SetWindowsHookExW(WH_KEYBOARD_LL, KeyLL, hi, 0);
    SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND, nullptr, WinEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
    SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, WinEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
    for (int i = 1; i <= 9; i++) RegisterHotKey(w, i, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, '0' + i);
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}

// Zones: your own snap layouts. Ctrl+Alt+1..9 puts the window you're in into zone 1..9 of the chosen layout, on the screen it is on.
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
#include <cstdio>
#include <string>
#include <vector>

static const wchar_t* kKey = L"Software\\Zones";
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

static void Snap(int idx) {
    HWND h = GetForegroundWindow(); if (!h) return; h = GetAncestor(h, GA_ROOT);
    wchar_t cls[64] = L""; GetClassNameW(h, cls, 64); if (!wcsncmp(cls, L"Shell_", 6) || !wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW")) return;
    if (!(GetWindowLongPtrW(h, GWL_STYLE) & WS_THICKFRAME)) return;   // can't be resized
    auto z = Layout(); if (idx >= (int)z.size()) return;
    MONITORINFO mi{sizeof mi}; if (!GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) return;
    RECT t = Place(mi.rcWork, z[idx], (int)Dw(L"Gap", 0)), wr, vb; if (IsZoomed(h) || IsIconic(h)) ShowWindow(h, SW_RESTORE);
    if (!GetWindowRect(h, &wr) || FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &vb, sizeof vb))) return;
    RECT n = {t.left + (wr.left - vb.left), t.top + (wr.top - vb.top), t.right + (wr.right - vb.right), t.bottom + (wr.bottom - vb.bottom)};   // the invisible borders stay outside
    SetWindowPos(h, nullptr, n.left, n.top, n.right - n.left, n.bottom - n.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_HOTKEY) { Snap((int)w - 1); return 0; }
    if (m == WM_CLOSE) { DestroyWindow(h); return 0; }
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(h, m, w, l);
}
static int SelfTest() {
    int bad = 0; auto ok = [&](const char* n, bool v) { printf("%s  %s\n", v ? "pass" : "FAIL", n); if (!v) bad++; };
    auto z = Parse(L"0,0,50,100;50,0,100,50;50,50,100,100"); ok("a custom layout is read", z.size() == 3 && z[1].x1 == 50 && z[1].y2 == 50);
    ok("junk and impossible zones are dropped", Parse(L"nonsense;10,10,5,50;0,0,100,100").size() == 1 && Parse(L"0,0,101,100").empty() && Parse(L"").empty());
    RECT wa = {0, 0, 1920, 1080}; RECT r = Place(wa, {50, 0, 100, 100}, 0); ok("the right half", r.left == 960 && r.right == 1920 && r.top == 0 && r.bottom == 1080);
    r = Place(wa, {0, 0, 50, 50}, 10); ok("a gap is split between neighbours", r.left == 10 && r.right == 955 && r.top == 10 && r.bottom == 535);
    ok("every preset has zones inside the screen", [] { for (int i = 0; i < 5; i++) for (auto& q : Preset(i)) if (q.x1 < 0 || q.x2 > 100 || q.x1 >= q.x2 || q.y1 >= q.y2) return false; return true; }());
    return bad;
}
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int) {
    int argc; wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc); std::wstring a = argc > 1 ? argv[1] : L"";
    if (a == L"--selftest") return SelfTest();
    HWND other = FindWindowW(L"ZonesCtl", nullptr);
    if (a == L"--quit") { if (other) PostMessageW(other, WM_CLOSE, 0, 0); return 0; }
    CreateMutexW(nullptr, TRUE, L"Local\\Zones"); if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    typedef BOOL(WINAPI * SDA)(HANDLE); if (auto f = (SDA)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")) f((HANDLE)-4);
    WNDCLASSW wc{}; wc.hInstance = hi; wc.lpfnWndProc = Proc; wc.lpszClassName = L"ZonesCtl"; RegisterClassW(&wc);
    HWND w = CreateWindowExW(WS_EX_TOOLWINDOW, L"ZonesCtl", L"Zones", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, hi, nullptr);
    for (int i = 1; i <= 9; i++) RegisterHotKey(w, i, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, '0' + i);
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}

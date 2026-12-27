// ColourPicker: press Ctrl+Alt+C, point at any pixel on any screen, click. Its colour code is on the clipboard.
// One exe, no runtime needed. Works on its own; UtilMax only starts and stops it.
//
//   ColourPicker.exe            wait for the hotkey (about nothing used while waiting)
//   ColourPicker.exe --pick     pick now: asks the waiting copy, or picks once and exits if there is none
//   ColourPicker.exe --quit     close the waiting copy
//   ColourPicker.exe --render out.png / --selftest      checks
//
// While picking: click or Enter copies, the wheel zooms, arrow keys move one pixel, right-click or Esc cancels.
// Settings and the last colours: HKCU\Software\ColourPicker (Format 0 HEX, 1 RGB, 2 HSL; History "RRGGBB,...").
#include "../common/draw.h"

static const wchar_t* kKey = L"Software\\ColourPicker";
enum { WM_APP_PICK = WM_APP + 1, T_FOLLOW = 1, T_DONE = 2 };
static HINSTANCE gInst;
static HWND gCtl, gNet, gLoupe;     // hidden owner, the click-catching sheet over all screens, the magnifier
static bool gOnce, gPicking;
static int gCells = 11;             // pixels across in the magnifier
static uint32_t gRgb;
static wstring gDone;               // after a pick: what the magnifier says for a moment
static POINT gLastAt;

static int Format() { DWORD v = 0, n = 4; RegGetValueW(HKEY_CURRENT_USER, kKey, L"Format", RRF_RT_REG_DWORD, nullptr, &v, &n); return v > 2 ? 0 : (int)v; }
static wstring Code(uint32_t c, int f) {
    int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255; wchar_t s[64];
    if (f == 1) swprintf(s, 64, L"rgb(%d, %d, %d)", r, g, b);
    else if (f == 2) {
        double R = r / 255., G = g / 255., B = b / 255., hi = std::max(R, std::max(G, B)), lo = std::min(R, std::min(G, B)), l = (hi + lo) / 2, d = hi - lo, h = 0, q = d == 0 ? 0 : d / (1 - std::fabs(2 * l - 1));
        if (d > 0) h = hi == R ? std::fmod((G - B) / d + 6, 6) : hi == G ? (B - R) / d + 2 : (R - G) / d + 4;
        swprintf(s, 64, L"hsl(%d, %d%%, %d%%)", int(h * 60 + .5) % 360, int(q * 100 + .5), int(l * 100 + .5));
    } else swprintf(s, 64, L"#%02X%02X%02X", r, g, b);
    return s;
}
static wstring AddHistory(const wstring& old, uint32_t c) {   // newest first, no repeats, 24 at most
    wchar_t s[8]; swprintf(s, 8, L"%02X%02X%02X", c >> 16 & 255, c >> 8 & 255, c & 255); wstring out = s, one; int n = 1;
    for (wchar_t ch : old + L",") if (ch == L',') { if (one.size() == 6 && one != s && n < 24) { out += L"," + one; n++; } one.clear(); } else one += ch;
    return out;
}
static void Remember(uint32_t c) {
    wchar_t b[512] = L""; DWORD n = sizeof b; RegGetValueW(HKEY_CURRENT_USER, kKey, L"History", RRF_RT_REG_SZ, nullptr, b, &n);
    wstring h = AddHistory(b, c); RegSetKeyValueW(HKEY_CURRENT_USER, kKey, L"History", REG_SZ, h.c_str(), DWORD((h.size() + 1) * 2));
}
static bool Copy(const wstring& s) {
    for (int i = 0; i < 10 && !OpenClipboard(gCtl); i++) { if (i == 9) return false; Sleep(20); }   // another program can hold it for a moment
    EmptyClipboard(); HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * 2); memcpy(GlobalLock(g), s.c_str(), (s.size() + 1) * 2); GlobalUnlock(g);
    bool ok = SetClipboardData(CF_UNICODETEXT, g) != nullptr; if (!ok) GlobalFree(g);
    CloseClipboard(); return ok;
}

// The magnifier: the pixels around the point, the middle one framed, with its colour and code below.
static Img Loupe(const std::vector<uint32_t>& px, int n, uint32_t mid, const wstring& text, float s) {
    int cell = std::max(4, int(132 * s / n)), g = cell * n, pad = int(8 * s), bar = int(30 * s), m = int(6 * s); Img o(g + 2 * pad + 2 * m, g + 2 * pad + bar + 2 * m); Surf f{o.w, o.h, o.px.data()};
    for (int i = 0; i < m; i++) Box(f, float(i), float(i) + 1, float(o.w - 2 * i), float(o.h - 2 * i), 16 * s - i, 0xFF000000, 0xFF000000, 0, .035f);   // a soft shadow
    Box(f, float(m), float(m), float(o.w - 2 * m), float(o.h - 2 * m), 12 * s, 0xFF24262B, 0xFF1A1B1F, 0x50FFFFFF);
    for (int y = 0; y < g; y++) for (int x = 0; x < g; x++) o.px[size_t(y + m + pad) * o.w + x + m + pad] = 0xFF000000 | (px[size_t(y / cell) * n + x / cell] & 0xFFFFFF);
    int c = m + pad + n / 2 * cell; bool light = ((mid >> 16 & 255) * 3 + (mid >> 8 & 255) * 6 + (mid & 255)) > 1400; uint32_t line = light ? 0xFF000000 : 0xFFFFFFFF;
    for (int i = -1; i <= cell; i++) for (int k : {-1, cell}) { o.px[size_t(c + i) * o.w + c + k] = line; o.px[size_t(c + k) * o.w + c + i] = line; }
    float by = float(m + pad + g), h = float(bar + pad);
    Box(f, float(m + pad), by + (h - 16 * s) / 2, 16 * s, 16 * s, 5 * s, 0xFF000000 | mid, 0xFF000000 | mid, 0x60FFFFFF);
    Img t = Text(text, 13 * s, 0xFFF1F2F5, g - int(24 * s)); Draw(f, t, std::round(m + pad + 24 * s), std::round(by + (h - t.h) / 2), float(t.w), float(t.h)); return o;
}
static void Show(const Img& i, POINT at, float s) {   // beside the pointer, on the side with room
    MONITORINFO mi{}; mi.cbSize = sizeof mi; GetMonitorInfoW(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), &mi); int off = int(18 * s);
    POINT p{at.x + off, at.y + off}, z{}; if (p.x + i.w > mi.rcMonitor.right) p.x = at.x - off - i.w;
    if (p.y + i.h > mi.rcMonitor.bottom) p.y = at.y - off - i.h;
    BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), i.w, -i.h, 1, 32, BI_RGB}; void* px; HDC dc = CreateCompatibleDC(nullptr); HBITMAP b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &px, nullptr, 0), o = (HBITMAP)SelectObject(dc, b);
    memcpy(px, i.px.data(), i.px.size() * 4); SIZE sz{i.w, i.h}; BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA}; UpdateLayeredWindow(gLoupe, nullptr, &p, &sz, dc, &z, 0, &bf, ULW_ALPHA);
    if (!IsWindowVisible(gLoupe)) SetWindowPos(gLoupe, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SelectObject(dc, o); DeleteObject(b); DeleteDC(dc);
}
static float ScaleAt(POINT p) {
    typedef HRESULT(WINAPI * F)(HMONITOR, int, UINT*, UINT*); static F f = (F)(void*)GetProcAddress(LoadLibraryW(L"shcore.dll"), "GetDpiForMonitor");
    UINT x = 96, y; if (f) f(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), 0, &x, &y);
    return x / 96.f;
}
static std::vector<uint32_t> Around(POINT p, int n) {   // the screen's own pixels (our windows are left out of captures)
    std::vector<uint32_t> v(size_t(n) * n); BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), n, -n, 1, 32, BI_RGB}; void* px; HDC s = GetDC(nullptr), dc = CreateCompatibleDC(s); HBITMAP b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &px, nullptr, 0), o = (HBITMAP)SelectObject(dc, b);
    memset(px, 0, v.size() * 4); BitBlt(dc, 0, 0, n, n, s, p.x - n / 2, p.y - n / 2, SRCCOPY); GdiFlush(); memcpy(v.data(), px, v.size() * 4); SelectObject(dc, o); DeleteObject(b); DeleteDC(dc); ReleaseDC(nullptr, s); return v;
}
static void Follow() {
    GetCursorPos(&gLastAt); auto v = Around(gLastAt, gCells); gRgb = v[size_t(gCells / 2) * gCells + gCells / 2] & 0xFFFFFF; float s = ScaleAt(gLastAt); Show(Loupe(v, gCells, gRgb, Code(gRgb, Format()), s), gLastAt, s);
}
static void Stop() {
    gPicking = false; KillTimer(gCtl, T_FOLLOW); ShowWindow(gNet, SW_HIDE); if (gDone.empty()) ShowWindow(gLoupe, SW_HIDE);
    if (gOnce && gDone.empty()) PostQuitMessage(0); else SetProcessWorkingSetSize(GetCurrentProcess(), SIZE_T(-1), SIZE_T(-1));
}
static void Take() {
    Follow(); wstring c = Code(gRgb, Format()); bool ok = Copy(c); Remember(gRgb); gDone = ok ? L"Copied" : L"Clipboard busy"; float s = ScaleAt(gLastAt);
    Show(Loupe(Around(gLastAt, gCells), gCells, gRgb, gDone + (ok ? L" " + Code(gRgb, 0) : L""), s), gLastAt, s); Stop(); SetTimer(gCtl, T_DONE, 900, nullptr);
}
static void Start() {
    if (gPicking) return;
    gPicking = true; gDone.clear(); KillTimer(gCtl, T_DONE);
    SetWindowPos(gNet, HWND_TOPMOST, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN), GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN), SWP_SHOWWINDOW);
    SetForegroundWindow(gNet); Follow(); SetTimer(gCtl, T_FOLLOW, 16, nullptr);   // only while picking
}
static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (h == gNet) switch (m) {
    case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, IDC_CROSS)); return TRUE;
    case WM_LBUTTONUP: if (gPicking) Take(); return 0;
    case WM_RBUTTONUP: if (gPicking) Stop(); return 0;
    case WM_MOUSEWHEEL: gCells = std::min(25, std::max(5, gCells + (GET_WHEEL_DELTA_WPARAM(w) > 0 ? -2 : 2))); return 0;
    case WM_KEYDOWN: { POINT p; GetCursorPos(&p); if (w == VK_ESCAPE) Stop(); else if (w == VK_RETURN) Take(); else if (w >= VK_LEFT && w <= VK_DOWN) SetCursorPos(p.x + (w == VK_RIGHT) - (w == VK_LEFT), p.y + (w == VK_DOWN) - (w == VK_UP)); return 0; }
    case WM_KILLFOCUS: if (gPicking) Stop(); return 0;   // something else came to the front
    }
    if (h == gCtl) switch (m) {
    case WM_HOTKEY: case WM_APP_PICK: Start(); return 0;
    case WM_TIMER: if (w == T_FOLLOW) { if (gPicking) Follow(); } else { KillTimer(h, T_DONE); gDone.clear(); ShowWindow(gLoupe, SW_HIDE); if (gOnce) PostQuitMessage(0); } return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static int SelfTest() {
    int bad = 0; auto ok = [&](const char* n, bool v) { printf("%s  %s\n", v ? "pass" : "FAIL", n); if (!v) bad++; };
    ok("HEX", Code(0x0A84FF, 0) == L"#0A84FF" && Code(0, 0) == L"#000000"); ok("RGB", Code(0x0A84FF, 1) == L"rgb(10, 132, 255)");
    ok("HSL", Code(0xFF0000, 2) == L"hsl(0, 100%, 50%)" && Code(0x336699, 2) == L"hsl(210, 50%, 40%)" && Code(0x808080, 2) == L"hsl(0, 0%, 50%)" && Code(0xFFFFFF, 2) == L"hsl(0, 0%, 100%)" && Code(0xFF00FF, 2) == L"hsl(300, 100%, 50%)");
    ok("history: newest first, no repeats", AddHistory(L"111111,222222,333333", 0x222222) == L"222222,111111,333333" && AddHistory(L"", 0xABCDEF) == L"ABCDEF" && AddHistory(L"junk,,123456", 1) == L"000001,123456");
    wstring h; for (int i = 0; i < 40; i++) h = AddHistory(h, i); ok("history: 24 at most", h.size() == 24 * 7 - 1);
    // the real screen: what we read is what Windows says is there
    POINT p{40, 60}; auto v = Around(p, 5); HDC d = GetDC(nullptr); COLORREF c = GetPixel(d, p.x, p.y); ReleaseDC(nullptr, d); uint32_t mid = v[12] & 0xFFFFFF, want = GetRValue(c) << 16 | GetGValue(c) << 8 | GetBValue(c);
    ok("reads the right pixel", mid == want); printf("%s\n", bad ? "SOME FAILED" : "all passed"); return bad;
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int) {
    gInst = hi; int argc; wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc); wstring a1 = argc > 1 ? argv[1] : L"";
    typedef BOOL(WINAPI * SDA)(HANDLE); if (auto f = (SDA)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")) f((HANDLE)-4);
    HWND other = FindWindowW(L"ColourPickerCtl", nullptr);
    if (a1 == L"--quit") { if (other) PostMessageW(other, WM_CLOSE, 0, 0); return 0; }
    if (other && a1.empty()) return 0;
    if (other && a1 == L"--pick") { DWORD pid; GetWindowThreadProcessId(other, &pid); AllowSetForegroundWindow(pid); PostMessageW(other, WM_APP_PICK, 0, 0); return 0; }
    ULONG_PTR gp; Gdiplus::GdiplusStartupInput gi; Gdiplus::GdiplusStartup(&gp, &gi, nullptr);
    if (a1 == L"--selftest") { int r = SelfTest(); fflush(stdout); return r; }
    if (a1 == L"--render" && argc > 2) { std::vector<uint32_t> v(121); for (int i = 0; i < 121; i++) v[i] = i % 11 < 5 ? 0x2B2D34 : i / 11 < 5 ? 0x0A84FF : 0x30D158; Img o = Loupe(v, 11, v[60], Code(v[60], 0), 1.25f); Img bg(o.w, o.h); std::fill(bg.px.begin(), bg.px.end(), 0xFFCDD6E4); Surf f{o.w, o.h, bg.px.data()}; Draw(f, o, 0, 0, float(o.w), float(o.h)); return !SavePng(bg, argv[2]); }
    gOnce = a1 == L"--pick";
    WNDCLASSW wc{}; wc.hInstance = hi; wc.lpfnWndProc = Proc; wc.hCursor = LoadCursorW(nullptr, IDC_CROSS); wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1));
    wc.lpszClassName = gOnce ? L"ColourPickerOnce" : L"ColourPickerCtl"; RegisterClassW(&wc); wstring cls = wc.lpszClassName; wc.lpszClassName = L"ColourPickerSheet"; RegisterClassW(&wc);
    gCtl = CreateWindowExW(WS_EX_TOOLWINDOW, cls.c_str(), L"ColourPicker", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, hi, nullptr);
    gNet = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"ColourPickerSheet", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, hi, nullptr); SetLayeredWindowAttributes(gNet, 0, 1, LWA_ALPHA);
    gLoupe = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, L"ColourPickerSheet", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, hi, nullptr);
    for (HWND h : {gNet, gLoupe}) SetWindowDisplayAffinity(h, 0x11);   // WDA_EXCLUDEFROMCAPTURE: so we read what's under them
    if (gOnce) Start();
    else { RegisterHotKey(gCtl, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'C'); RegisterHotKey(gCtl, 2, MOD_WIN | MOD_SHIFT | MOD_NOREPEAT, 'C'); }   // the second only where Windows doesn't keep it for itself. No keyboard hook to get it anyway: with one, Kaspersky takes this for a trojan
    if (!gOnce) SetProcessWorkingSetSize(GetCurrentProcess(), SIZE_T(-1), SIZE_T(-1));
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}

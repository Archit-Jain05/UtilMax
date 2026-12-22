// DockIt settings: the window around the Flutter app. Built with MinGW g++ against the engine's C interface
// (flutter_windows.h), so no Visual Studio is needed; `flutter build windows` with windows\runner still works where it is.
//   DockItSettings.exe                 the window (one at a time: a second start brings the first forward)
//   DockItSettings.exe --shot out.png  draw it unseen, save a picture, quit (for checking the look)
#include "draw.h"
#include <dwmapi.h>
#include <string>
#include "flutter_windows.h"

static FlutterDesktopViewControllerRef gCtl;
static HWND gTop, gView;
static std::wstring gShot;
static float gScale = 1;

static void Shot() {   // the whole window, frame and all, as the screen would show it
    RECT r; GetWindowRect(gTop, &r); int w = r.right - r.left, h = r.bottom - r.top; Img o(w, h);
    BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
    HDC sc = GetDC(nullptr), dc = CreateCompatibleDC(sc); void* bits; HBITMAP b = CreateDIBSection(sc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); HGDIOBJ old = SelectObject(dc, b);
    PrintWindow(gTop, dc, 2);   // PW_RENDERFULLCONTENT
    memcpy(o.px.data(), bits, size_t(w) * h * 4); for (auto& p : o.px) p |= 0xFF000000;
    SelectObject(dc, old); DeleteObject(b); DeleteDC(dc); ReleaseDC(nullptr, sc); SavePng(o, gShot.c_str());
}

static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (gCtl) { LRESULT r; if (FlutterDesktopViewControllerHandleTopLevelWindowProc(gCtl, h, m, w, l, &r)) return r; }
    switch (m) {
    case WM_SIZE: if (gView) { RECT r; GetClientRect(h, &r); MoveWindow(gView, 0, 0, r.right, r.bottom, TRUE); } return 0;
    case WM_ACTIVATE: if (gView) SetFocus(gView); return 0;
    case WM_GETMINMAXINFO: { auto* i = (MINMAXINFO*)l; float s = GetDpiForWindow(h) / 96.f; i->ptMinTrackSize = {LONG(480 * s), LONG(520 * s)}; return 0; }
    case WM_DPICHANGED: { RECT* r = (RECT*)l; SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_TIMER: KillTimer(h, w); Shot(); DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int argc; wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc); if (argc > 2 && !wcscmp(argv[1], L"--shot")) gShot = argv[2];
    if (gShot.empty()) {
        CreateMutexW(nullptr, TRUE, L"Local\\DockItSettings");
        if (GetLastError() == ERROR_ALREADY_EXISTS) { if (HWND o = FindWindowW(L"DockItSettingsWnd", nullptr)) { if (IsIconic(o)) ShowWindow(o, SW_RESTORE); SetForegroundWindow(o); } return 0; }
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);   // (the engine's touch and accessibility parts need it)
    ULONG_PTR gp; Gdiplus::GdiplusStartupInput gi; Gdiplus::GdiplusStartup(&gp, &gi, nullptr);
    wchar_t b[MAX_PATH]; GetModuleFileNameW(nullptr, b, MAX_PATH); *wcsrchr(b, L'\\') = 0; std::wstring dir = b;
    std::wstring assets = dir + L"\\data\\flutter_assets", icu = dir + L"\\data\\icudtl.dat", aot = dir + L"\\data\\app.so";
    FlutterDesktopEngineProperties p{}; p.assets_path = assets.c_str(); p.icu_data_path = icu.c_str(); p.aot_library_path = aot.c_str();
    FlutterDesktopEngineRef eng = FlutterDesktopEngineCreate(&p); if (!eng) return 1;

    WNDCLASSW wc{}; wc.lpfnWndProc = Proc; wc.hInstance = hi; wc.lpszClassName = L"DockItSettingsWnd"; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1)); RegisterClassW(&wc);
    // centred on the screen with the mouse, as tall as fits
    POINT pt; GetCursorPos(&pt); MONITORINFO mi{sizeof mi}; HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST); GetMonitorInfoW(mon, &mi);
    gScale = FlutterDesktopGetDpiForMonitor(mon) / 96.f; RECT a = mi.rcWork;
    int W = std::min(int(620 * gScale), int(a.right - a.left)), H = std::min(int(820 * gScale), int(a.bottom - a.top) - int(40 * gScale));
    int X = a.left + (a.right - a.left - W) / 2, Y = a.top + (a.bottom - a.top - H) / 2;
    // the picture: on screen but see-through and click-through, so nobody sees it (an off-screen window doesn't draw)
    DWORD ex = gShot.empty() ? 0 : WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;
    gTop = CreateWindowExW(ex, wc.lpszClassName, L"DockIt settings", WS_OVERLAPPEDWINDOW, X, Y, W, H, nullptr, nullptr, hi, nullptr);
    if (!gShot.empty()) SetLayeredWindowAttributes(gTop, 0, 1, LWA_ALPHA);
    BOOL dark = TRUE; DwmSetWindowAttribute(gTop, 20, &dark, sizeof dark);                 // DWMWA_USE_IMMERSIVE_DARK_MODE
    COLORREF black = 0; DwmSetWindowAttribute(gTop, 35, &black, sizeof black);             // DWMWA_CAPTION_COLOR: one with the page

    RECT r; GetClientRect(gTop, &r);
    gCtl = FlutterDesktopViewControllerCreate(r.right, r.bottom, eng); if (!gCtl) return 2;   // (it owns the engine now)
    gView = FlutterDesktopViewGetHWND(FlutterDesktopViewControllerGetView(gCtl));
    SetParent(gView, gTop); MoveWindow(gView, 0, 0, r.right, r.bottom, TRUE); SetFocus(gView);
    FlutterDesktopEngineSetNextFrameCallback(eng, [](void*) {   // shown once there is something to show
        ShowWindow(gTop, gShot.empty() ? SW_SHOWNORMAL : SW_SHOWNOACTIVATE); if (!gShot.empty()) SetTimer(gTop, 1, 3000, nullptr); }, nullptr);
    FlutterDesktopViewControllerForceRedraw(gCtl);
    MSG m; while (GetMessageW(&m, nullptr, 0, 0)) { TranslateMessage(&m); DispatchMessageW(&m); }
    FlutterDesktopViewControllerDestroy(gCtl);
    return 0;
}

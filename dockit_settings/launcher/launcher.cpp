// DockIt Settings: the window around the Flutter app. Built with MinGW g++ against the engine's C interface
// (flutter_windows.h), so no Visual Studio is needed; `flutter build windows` with windows\runner still works where it is.
//   DockItSettings.exe [--tab pins --pick 2]   one window at a time (a second start brings the first forward);
//                                             its arguments are handed to the app (main's arguments)
// It only opens a window. (A screen-capture mode once used for checking the look made antivirus programs delete it.)
#ifndef UNICODE
#define UNICODE
#endif
#define WINVER 0x0A00          // Windows 10 and up: per-monitor DPI
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <dwmapi.h>
#include <string>
#include <vector>
#include "flutter_windows.h"

static FlutterDesktopViewControllerRef gCtl;
static HWND gTop, gView;

static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (gCtl) { LRESULT r; if (FlutterDesktopViewControllerHandleTopLevelWindowProc(gCtl, h, m, w, l, &r)) return r; }
    switch (m) {
    case WM_SIZE: if (gView) { RECT r; GetClientRect(h, &r); MoveWindow(gView, 0, 0, r.right, r.bottom, TRUE); } return 0;
    case WM_ACTIVATE: if (gView) SetFocus(gView); return 0;
    case WM_GETMINMAXINFO: { auto* i = (MINMAXINFO*)l; float s = GetDpiForWindow(h) / 96.f; i->ptMinTrackSize = {LONG(860 * s), LONG(600 * s)}; return 0; }
    case WM_DPICHANGED: { RECT* r = (RECT*)l; SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CreateMutexW(nullptr, TRUE, L"Local\\DockItSettings");
    if (GetLastError() == ERROR_ALREADY_EXISTS) { if (HWND o = FindWindowW(L"DockItSettingsWnd", nullptr)) { if (IsIconic(o)) ShowWindow(o, SW_RESTORE); SetForegroundWindow(o); } return 0; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);   // (the engine's touch and accessibility parts need it)
    int argc; wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    wchar_t b[MAX_PATH]; GetModuleFileNameW(nullptr, b, MAX_PATH); *wcsrchr(b, L'\\') = 0; std::wstring dir = b;
    std::wstring assets = dir + L"\\data\\flutter_assets", icu = dir + L"\\data\\icudtl.dat", aot = dir + L"\\data\\app.so";
    FlutterDesktopEngineProperties p{}; p.assets_path = assets.c_str(); p.icu_data_path = icu.c_str(); p.aot_library_path = aot.c_str();
    std::vector<std::string> args; std::vector<const char*> argp;
    for (int i = 1; i < argc; i++) { int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr); std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, &s[0], n, nullptr, nullptr); s.resize(n - 1); args.push_back(s); }
    for (auto& s : args) argp.push_back(s.c_str()); p.dart_entrypoint_argc = (int)argp.size(); p.dart_entrypoint_argv = argp.data();
    FlutterDesktopEngineRef eng = FlutterDesktopEngineCreate(&p); if (!eng) return 1;

    WNDCLASSW wc{}; wc.lpfnWndProc = Proc; wc.hInstance = hi; wc.lpszClassName = L"DockItSettingsWnd"; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1)); RegisterClassW(&wc);   // (no background brush: it would cover the Flutter view)
    // centred on the screen with the mouse, as tall as fits
    POINT pt; GetCursorPos(&pt); MONITORINFO mi{sizeof mi}; HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST); GetMonitorInfoW(mon, &mi);
    float s = FlutterDesktopGetDpiForMonitor(mon) / 96.f; RECT a = mi.rcWork;
    int W = std::min(int(1040 * s), int(a.right - a.left)), H = std::min(int(760 * s), int(a.bottom - a.top) - int(40 * s));
    gTop = CreateWindowExW(0, wc.lpszClassName, L"DockIt Settings", WS_OVERLAPPEDWINDOW, a.left + (a.right - a.left - W) / 2, a.top + (a.bottom - a.top - H) / 2, W, H, nullptr, nullptr, hi, nullptr);
    BOOL dark = TRUE; DwmSetWindowAttribute(gTop, 20, &dark, sizeof dark);                 // DWMWA_USE_IMMERSIVE_DARK_MODE
    COLORREF black = 0; DwmSetWindowAttribute(gTop, 35, &black, sizeof black);             // DWMWA_CAPTION_COLOR: one with the page

    RECT r; GetClientRect(gTop, &r);
    gCtl = FlutterDesktopViewControllerCreate(r.right, r.bottom, eng); if (!gCtl) return 2;   // (it owns the engine now)
    gView = FlutterDesktopViewGetHWND(FlutterDesktopViewControllerGetView(gCtl));
    SetParent(gView, gTop); MoveWindow(gView, 0, 0, r.right, r.bottom, TRUE); SetFocus(gView);
    FlutterDesktopEngineSetNextFrameCallback(eng, [](void*) { ShowWindow(gTop, SW_SHOWNORMAL); }, nullptr);   // shown once there is something to show
    FlutterDesktopViewControllerForceRedraw(gCtl);
    MSG m; while (GetMessageW(&m, nullptr, 0, 0)) { TranslateMessage(&m); DispatchMessageW(&m); }
    FlutterDesktopViewControllerDestroy(gCtl);
    return 0;
}

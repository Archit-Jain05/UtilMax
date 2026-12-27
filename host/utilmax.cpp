// UtilMax: one switch per utility. A tray icon that starts and stops separate programs and otherwise does nothing.
//
//   UtilMax.exe                  run in the tray and open the window
//   UtilMax.exe --tray           run in the tray only (used when Windows starts)
//   UtilMax.exe --status         one line per utility: id|name|installed|running|on|version|path
//   UtilMax.exe --on ID / --off ID     like the switch in the window (waits, prints the result)
//   UtilMax.exe --quit
//   UtilMax.exe --release        undo what switching apps off changed in their settings (run by the uninstaller)
//
// Every utility is its own program that also works and is released without UtilMax:
//   dockit, picker, taskbar, zones       come with UtilMax (beside this exe)
//   livewall, audiosplit, pocketdesk, projecto       installed by their own setups; UtilMax finds them
// Switches: HKCU\Software\UtilMax, a DWORD per id. The window writes them; this program watches and acts. The first
// run only writes down what is running already: nothing is started or stopped until a switch is used.
// What a stop changes in another app's settings is kept under HKCU\Software\UtilMax\<id>, and put back on start.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
using std::wstring;

static const wchar_t* kKey = L"Software\\UtilMax";
static const wchar_t* kRun = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
enum { WM_TRAY = WM_APP + 1, WM_APP_CHANGED, WM_APP_SAY, WM_APP_OPEN };
static HINSTANCE gInst; static HWND gWnd; static UINT gTaskbar; static NOTIFYICONDATAW gNid{};

// ---------------------------------------------------------------- small helpers
static wstring Env(const wchar_t* s) { wchar_t b[1024]; ExpandEnvironmentStringsW(s, b, 1024); return b; }
static bool Exists(const wstring& f) { DWORD a = GetFileAttributesW(f.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
static wstring Here() { wchar_t b[1024]; GetModuleFileNameW(nullptr, b, 1024); wstring s = b; return s.substr(0, s.find_last_of(L'\\') + 1); }
static wstring Lower(wstring s) { CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
static bool GetDw(const wstring& key, const wstring& name, DWORD& v) { DWORD n = 4; return !RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name.c_str(), RRF_RT_REG_DWORD, nullptr, &v, &n); }
static DWORD Dw(const wstring& key, const wstring& name, DWORD def) { DWORD v; return GetDw(key, name, v) ? v : def; }
static void SetDw(const wstring& key, const wstring& name, DWORD v) { RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name.c_str(), REG_DWORD, &v, 4); }
static wstring Str(const wstring& key, const wstring& name) {
    DWORD n = 0; if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name.c_str(), RRF_RT_REG_SZ, nullptr, nullptr, &n) || n < 2) return L"";
    wstring s(n / 2, 0); if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name.c_str(), RRF_RT_REG_SZ, nullptr, &s[0], &n)) return L"";
    s.resize(wcslen(s.c_str())); return s;
}
static void SetStr(const wstring& key, const wstring& name, const wstring& v) { RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name.c_str(), REG_SZ, v.c_str(), DWORD((v.size() + 1) * 2)); }
static void Del(const wstring& key, const wstring& name) { RegDeleteKeyValueW(HKEY_CURRENT_USER, key.c_str(), name.c_str()); }
static void Say(const wstring& s) { char b[8192]; int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), -1, b, sizeof b, nullptr, nullptr); if (n > 1) fputs(b, stdout); fflush(stdout); }
static wstring Version(const wstring& f) {
    DWORD h, n = GetFileVersionInfoSizeW(f.c_str(), &h); if (!n) return L"";
    std::vector<BYTE> b(n); VS_FIXEDFILEINFO* v; UINT l; if (!GetFileVersionInfoW(f.c_str(), 0, n, b.data()) || !VerQueryValueW(b.data(), L"\\", (void**)&v, &l)) return L"";
    return std::to_wstring(HIWORD(v->dwFileVersionMS)) + L"." + std::to_wstring(LOWORD(v->dwFileVersionMS)) + L"." + std::to_wstring(HIWORD(v->dwFileVersionLS));
}
// The process running this file (by name when Windows won't tell the path of one with higher rights).
static DWORD PidOf(const wstring& path) {
    wstring want = Lower(path), name = want.substr(want.find_last_of(L'\\') + 1); DWORD hit = 0; HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); PROCESSENTRY32W e; e.dwSize = sizeof e;
    for (BOOL k = Process32FirstW(s, &e); k && !hit; k = Process32NextW(s, &e)) if (Lower(e.szExeFile) == name) {
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID); wchar_t b[1024]; DWORD n = 1024; if (!p) { hit = e.th32ProcessID; break; }
        if (!QueryFullProcessImageNameW(p, 0, b, &n) || Lower(b) == want) hit = e.th32ProcessID;
        CloseHandle(p); }
    CloseHandle(s); return hit;
}
static bool WaitFor(std::function<bool()> f, int ms) { for (int t = 0; t < ms; t += 100) { if (f()) return true; Sleep(100); } return f(); }
static bool Start(const wstring& exe, const wstring& args = L"", bool hidden = false) {
    wstring c = L"\"" + exe + L"\"" + (args.empty() ? L"" : L" " + args); STARTUPINFOW si{}; si.cb = sizeof si; if (hidden) { si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE; } PROCESS_INFORMATION pi;
    if (!CreateProcessW(exe.c_str(), &c[0], nullptr, nullptr, FALSE, hidden ? CREATE_NO_WINDOW : 0, nullptr, exe.substr(0, exe.find_last_of(L'\\')).c_str(), &si, &pi)) return false;
    AllowSetForegroundWindow(pi.dwProcessId); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return true;
}
static int RunWait(const wstring& exe, const wstring& args, bool admin) {   // exit code, or -1 (not started, or the permission prompt was refused)
    SHELLEXECUTEINFOW s{}; s.cbSize = sizeof s; s.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI; s.lpVerb = admin ? L"runas" : L"open"; s.lpFile = exe.c_str(); s.lpParameters = args.c_str(); s.nShow = SW_HIDE;
    if (!ShellExecuteExW(&s) || !s.hProcess) return -1;
    WaitForSingleObject(s.hProcess, 30000); DWORD c = 1; GetExitCodeProcess(s.hProcess, &c); CloseHandle(s.hProcess); return (int)c;
}
static void CloseWindowsOf(DWORD pid) {
    EnumWindows([](HWND h, LPARAM p) -> BOOL { DWORD q; GetWindowThreadProcessId(h, &q); if (q == (DWORD)p && IsWindowVisible(h) && !GetWindow(h, GW_OWNER)) PostMessageW(h, WM_CLOSE, 0, 0); return TRUE; }, pid);
}
// Another app's own "start with Windows" entry: taken out while its switch is off, put back exactly as it was.
static void ParkRun(const wstring& id, const wchar_t* name) { wstring v = Str(kRun, name); if (!v.empty()) { SetStr(wstring(kKey) + L"\\" + id, L"Run", v); Del(kRun, name); } }
static void UnparkRun(const wstring& id, const wchar_t* name) { wstring k = wstring(kKey) + L"\\" + id, v = Str(k, L"Run"); if (!v.empty()) { if (Str(kRun, name).empty()) SetStr(kRun, name, v); Del(k, L"Run"); } }

// ---------------------------------------------------------------- the utilities
struct Util {
    const wchar_t *id, *name; std::vector<wstring> places;   // where its program can be; the first that exists counts
    bool atStart;                                            // started with UtilMax when its switch is on
    std::function<bool(const wstring& exe, bool ask)> on;    // ask: may show a permission prompt
    std::function<bool(const wstring& exe, bool ask)> off;
    std::function<bool(const wstring& exe)> running;
};
static bool ByExe(const wstring& exe) { return PidOf(exe) != 0; }
// DockIt and the colour picker run once per user (a second copy just exits): whichever copy runs, UtilMax's own or one
// installed by itself, is the one the switch shows and stops.
static bool CloseCtl(const wchar_t* cls) { if (HWND h = FindWindowW(cls, nullptr)) PostMessageW(h, WM_CLOSE, 0, 0); return WaitFor([&] { return !FindWindowW(cls, nullptr); }, 4000); }
static const wstring kLw = L"Software\\LiveWall", kLwSaved = L"Software\\UtilMax\\livewall", kPdSaved = L"Software\\UtilMax\\pocketdesk";

static std::vector<Util>& Utils() {
    static std::vector<Util> u = {
        {L"dockit", L"DockIt", {Here() + L"DockIt.exe", Env(L"%LOCALAPPDATA%\\Programs\\DockIt\\DockIt.exe")}, true,
            [](const wstring& e, bool) { return Start(e); }, [](const wstring&, bool) { return CloseCtl(L"DockItCtl"); }, [](const wstring&) { return FindWindowW(L"DockItCtl", nullptr) != nullptr; }},
        {L"picker", L"Colour picker", {Here() + L"ColourPicker.exe", Env(L"%LOCALAPPDATA%\\Programs\\ColourPicker\\ColourPicker.exe")}, true,
            [](const wstring& e, bool) { return Start(e); }, [](const wstring&, bool) { return CloseCtl(L"ColourPickerCtl"); }, [](const wstring&) { return FindWindowW(L"ColourPickerCtl", nullptr) != nullptr; }},
        {L"taskbar", L"Taskbar auto-hide", {Here() + L"TaskbarAutohide.exe", Env(L"%LOCALAPPDATA%\\Programs\\TaskbarAutohide\\TaskbarAutohide.exe")}, true,
            [](const wstring& e, bool) { return Start(e); }, [](const wstring&, bool) { return CloseCtl(L"TaskbarAutohideCtl"); }, [](const wstring&) { return FindWindowW(L"TaskbarAutohideCtl", nullptr) != nullptr; }},
        {L"zones", L"Zones", {Here() + L"Zones.exe", Env(L"%LOCALAPPDATA%\\Programs\\Zones\\Zones.exe")}, true,
            [](const wstring& e, bool) { return Start(e); }, [](const wstring&, bool) { return CloseCtl(L"ZonesCtl"); }, [](const wstring&) { return FindWindowW(L"ZonesCtl", nullptr) != nullptr; }},
        {L"livewall", L"LiveWall", {Env(L"%ProgramFiles%\\LiveWall\\livewall.exe")}, true,
            [](const wstring& e, bool) {   // its own two switches back to what they were, then the app
                for (auto n : {L"DesktopEnabled", L"LockEnabled"}) { DWORD v; if (GetDw(kLwSaved, n, v)) { SetDw(kLw, n, v); Del(kLwSaved, n); } }
                UnparkRun(L"livewall", L"LiveWall"); return Start(e); },
            [](const wstring& e, bool) {   // off the way its own settings do it: Windows' wallpaper and lock screen come back, then the app closes
                HWND h = FindWindowW(L"LiveWallMsg", nullptr);
                for (auto n : {L"DesktopEnabled", L"LockEnabled"}) { SetDw(kLwSaved, n, Dw(kLw, n, 1)); SetDw(kLw, n, 0); }
                ParkRun(L"livewall", L"LiveWall"); Sleep(2500); if (h) PostMessageW(h, WM_CLOSE, 0, 0);
                return WaitFor([] { return !FindWindowW(L"LiveWallMsg", nullptr); }, 5000); },
            [](const wstring&) { return FindWindowW(L"LiveWallMsg", nullptr) != nullptr; }},   // (its lock screen helper has the same file name)
        {L"audiosplit", L"AudioSplit", {Env(L"%LOCALAPPDATA%\\Programs\\AudioSplit\\AudioSplit.exe")}, false,   // a window you open when you need it
            [](const wstring& e, bool) { return Start(e); },
            [](const wstring& e, bool) { DWORD p = PidOf(e); if (p) CloseWindowsOf(p); return WaitFor([&] { return !PidOf(e); }, 6000); }, ByExe},   // closing puts the sound output back
        {L"pocketdesk", L"PocketDesk server", {Env(L"%LOCALAPPDATA%\\PocketDesk\\Desk.exe")}, false,   // its own log-on task starts it
            [](const wstring& e, bool ask) {
                if (RunWait(L"schtasks.exe", L"/Run /TN PocketDesk", false) != 0 && (!ask || RunWait(Here() + L"UtilMax.exe", L"--admin pocketdesk-on", true) != 0)) return false;
                Del(kPdSaved, L"TaskOff"); return WaitFor([&] { return ByExe(e); }, 10000); },
            [](const wstring& e, bool ask) {
                if (!ask || RunWait(Here() + L"UtilMax.exe", L"--admin pocketdesk-off", true) != 0) return false;
                SetDw(kPdSaved, L"TaskOff", 1); return WaitFor([&] { return !ByExe(e); }, 8000); }, ByExe},
        {L"projecto", L"Project tracker", {Env(L"%LOCALAPPDATA%\\Programs\\Projecto\\projects_tracker.exe")}, true,
            [](const wstring& e, bool) { UnparkRun(L"projecto", L"ProjectsTracker"); return Start(e, L"--hidden"); },
            [](const wstring& e, bool) {   // closing its window only hides it, so it's ended; it only reads the projects, and saves its settings as they change
                ParkRun(L"projecto", L"ProjectsTracker"); if (DWORD p = PidOf(e)) if (HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, p)) { TerminateProcess(h, 0); CloseHandle(h); }
                return WaitFor([&] { return !PidOf(e); }, 4000); }, ByExe},
    };
    return u;
}
static wstring Exe(const Util& u) {
    if (!wcscmp(u.id, L"livewall")) { wstring p = Str(kLw, L"ExePath"); if (Exists(p)) return p; }
    for (auto& p : u.places) if (Exists(p)) return p;
    return L"";
}
static Util* Find(const wstring& id) { for (auto& u : Utils()) if (id == u.id) return &u; return nullptr; }
static bool Running(const Util& u) { wstring e = Exe(u); return !e.empty() && u.running(e); }

// The part that needs administrator rights, and nothing else: PocketDesk's log-on task.
static int Admin(const wstring& what) {
    auto t = [](const wchar_t* a) { return RunWait(L"schtasks.exe", a, false); };
    if (what == L"pocketdesk-off") { t(L"/End /TN PocketDesk"); return t(L"/Change /TN PocketDesk /DISABLE"); }
    if (what == L"pocketdesk-on") { t(L"/Change /TN PocketDesk /ENABLE"); return t(L"/Run /TN PocketDesk"); }
    if (what == L"pocketdesk-enable") return t(L"/Change /TN PocketDesk /ENABLE");
    return 2;
}

// --release, run when UtilMax is uninstalled: gives each app back what switching it off through UtilMax took away, so it
// is set up as it was before (LiveWall's two switches and startup entry, the tracker's startup entry, PocketDesk's
// log-on task, which needs the permission prompt). Nothing is started now: they start at the next sign-in, as before.
static int Release() {
    for (auto n : {L"DesktopEnabled", L"LockEnabled"}) { DWORD v; if (GetDw(kLwSaved, n, v)) { SetDw(kLw, n, v); Del(kLwSaved, n); } }
    UnparkRun(L"livewall", L"LiveWall"); UnparkRun(L"projecto", L"ProjectsTracker");
    int bad = 0; DWORD off;
    if (GetDw(kPdSaved, L"TaskOff", off) && off) { if (RunWait(Here() + L"UtilMax.exe", L"--admin pocketdesk-enable", true) == 0) Del(kPdSaved, L"TaskOff"); else bad = 1; }
    return bad;
}

// Makes a utility match its switch. If that didn't work the switch goes back, so it never lies.
static CRITICAL_SECTION gOne;
static bool Apply(Util& u, bool on, bool ask) {
    EnterCriticalSection(&gOne); wstring e = Exe(u); bool ok = !e.empty();
    if (ok && u.running(e) != on) { ok = on ? u.on(e, ask) : u.off(e, ask); if (ok && on) ok = WaitFor([&] { return u.running(e); }, 6000); }
    if (!ok && ask) { SetDw(kKey, u.id, e.empty() ? 0 : u.running(e)); if (gWnd) PostMessageW(gWnd, WM_APP_SAY, on, (LPARAM)&u); }
    LeaveCriticalSection(&gOne); return ok;
}
struct Job { Util* u; bool on, ask; };
static void ApplyLater(Util& u, bool on, bool ask) {
    CloseHandle(CreateThread(nullptr, 0, [](LPVOID p) -> DWORD { Job j = *(Job*)p; delete (Job*)p; CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); Apply(*j.u, j.on, j.ask); CoUninitialize(); return 0; }, new Job{&u, on, ask}, 0, nullptr));
}

// ---------------------------------------------------------------- tray
static bool StartsWithWindows() { return !Str(kRun, L"UtilMax").empty(); }
static void OpenWindow() { wstring e = Here() + L"app\\UtilMaxSettings.exe"; if (Exists(e)) Start(e); else MessageBoxW(nullptr, L"The settings window (app\\UtilMaxSettings.exe) is missing.", L"UtilMax", MB_ICONINFORMATION); }
static void TrayMenu() {
    enum { OPEN = 1, BOOT, QUIT, FIRST = 10 }; HMENU m = CreatePopupMenu(); auto& us = Utils();
    AppendMenuW(m, MF_STRING, OPEN, L"Open UtilMax"); SetMenuDefaultItem(m, OPEN, FALSE); AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    for (size_t i = 0; i < us.size(); i++) if (!Exe(us[i]).empty()) AppendMenuW(m, UINT(MF_STRING | (Running(us[i]) ? MF_CHECKED : 0)), FIRST + i, us[i].name);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr); AppendMenuW(m, UINT(MF_STRING | (StartsWithWindows() ? MF_CHECKED : 0)), BOOT, L"Start with Windows"); AppendMenuW(m, MF_STRING, QUIT, L"Exit");
    POINT p; GetCursorPos(&p); SetForegroundWindow(gWnd); int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, gWnd, nullptr); DestroyMenu(m);
    if (c == OPEN) OpenWindow();
    if (c == BOOT) { if (StartsWithWindows()) Del(kRun, L"UtilMax"); else SetStr(kRun, L"UtilMax", L"\"" + Here() + L"UtilMax.exe\" --tray"); }
    if (c == QUIT) DestroyWindow(gWnd);
    if (c >= FIRST) { Util& u = us[c - FIRST]; SetDw(kKey, u.id, !Running(u)); }   // the watch below does the rest
}
static std::vector<int> gSeen;   // the switches as last acted on
static void Changed() {
    auto& us = Utils(); for (size_t i = 0; i < us.size(); i++) { int v = (int)Dw(kKey, us[i].id, 0); if (v != gSeen[i]) { gSeen[i] = v; if (Running(us[i]) != !!v) ApplyLater(us[i], v, true); } }
}
static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == gTaskbar && gTaskbar) { Shell_NotifyIconW(NIM_ADD, &gNid); return 0; }   // Explorer restarted
    switch (m) {
    case WM_TRAY: if (l == WM_LBUTTONDBLCLK) OpenWindow(); else if (l == WM_RBUTTONUP) TrayMenu(); return 0;
    case WM_APP_OPEN: OpenWindow(); return 0;
    case WM_APP_CHANGED: Changed(); return 0;
    case WM_APP_SAY: {
        Util* u = (Util*)l; gNid.uFlags |= NIF_INFO; gNid.dwInfoFlags = NIIF_WARNING; wcscpy(gNid.szInfoTitle, u->name);
        wcscpy(gNid.szInfo, Exe(*u).empty() ? L"It isn't installed on this PC." : w ? L"It didn't start, so its switch is off again." : L"It is still running, so its switch is on again."); Shell_NotifyIconW(NIM_MODIFY, &gNid); gNid.uFlags &= ~NIF_INFO; return 0; }
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY:   // the two that came with UtilMax close with it (not a DockIt installed by itself); the other apps carry on
        for (auto c : {L"DockItCtl", L"ColourPickerCtl", L"TaskbarAutohideCtl", L"ZonesCtl"}) if (HWND x = FindWindowW(c, nullptr)) {
            DWORD pid; GetWindowThreadProcessId(x, &pid); wchar_t b[1024]; DWORD n = 1024; HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            bool ours = p && QueryFullProcessImageNameW(p, 0, b, &n) && Lower(b).rfind(Lower(Here()), 0) == 0; if (p) CloseHandle(p);
            if (ours) PostMessageW(x, WM_CLOSE, 0, 0);
        }
        Shell_NotifyIconW(NIM_DELETE, &gNid); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// --selftest: the one thing here that could lose somebody's setting: another app's startup entry, taken out and put back
static int SelfTest() {
    int bad = 0; auto ok = [&](const wchar_t* n, bool v) { Say(wstring(v ? L"pass  " : L"FAIL  ") + n + L"\n"); if (!v) bad++; }; const wchar_t* n = L"UtilMax self-test"; const wstring v = L"\"C:\\x y\\z.exe\" --hidden", k = wstring(kKey) + L"\\selftest";
    HKEY was; bool existed = !RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_READ, &was); if (existed) RegCloseKey(was);   // (left as it was found)
    SetStr(kRun, n, v); ParkRun(L"selftest", n); ok(L"switching off takes the startup entry out and keeps it", Str(kRun, n).empty() && Str(k, L"Run") == v);
    ParkRun(L"selftest", n); ok(L"switching off twice doesn't lose it", Str(k, L"Run") == v); UnparkRun(L"selftest", n); ok(L"switching on puts it back exactly", Str(kRun, n) == v && Str(k, L"Run").empty());
    Del(kRun, n); UnparkRun(L"selftest", n); ok(L"nothing kept, nothing added", Str(kRun, n).empty()); RegDeleteTreeW(HKEY_CURRENT_USER, k.c_str());
    { SetDw(k, L"saved", 7); DWORD v = 0; GetDw(k, L"saved", v); Del(k, L"saved"); ok(L"saved values can be kept and removed", v == 7 && !GetDw(k, L"saved", v)); RegDeleteTreeW(HKEY_CURRENT_USER, k.c_str()); }
    ok(L"finds a running program by its file", PidOf(Here() + L"UtilMax.exe") != 0 && !PidOf(L"C:\\nowhere\\UtilMax.exe")); ok(L"unknown admin jobs are refused", Admin(L"anything else") == 2);
    if (!existed) RegDeleteKeyW(HKEY_CURRENT_USER, kKey);
    return bad;
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int) {
    gInst = hi; InitializeCriticalSection(&gOne); int argc; wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc); wstring a1 = argc > 1 ? argv[1] : L"", a2 = argc > 2 ? argv[2] : L"";
    if (a1 == L"--admin") return Admin(a2);
    if (a1 == L"--status") { for (auto& u : Utils()) { wstring e = Exe(u); bool r = Running(u); Say(wstring(u.id) + L"|" + u.name + L"|" + (e.empty() ? L"0|" : L"1|") + (r ? L"1|" : L"0|") + (Dw(kKey, u.id, r) ? L"1|" : L"0|") + Version(e) + L"|" + e + L"\n"); } return 0; }
    if (a1 == L"--selftest") return SelfTest();
    if (a1 == L"--release") return Release();
    HWND other = FindWindowW(L"UtilMaxHost", nullptr);
    if (a1 == L"--quit") { if (other) PostMessageW(other, WM_CLOSE, 0, 0); return 0; }
    if (a1 == L"--on" || a1 == L"--off") {
        Util* u = Find(a2); if (!u) { Say(L"no utility called " + a2 + L"\n"); return 2; }
        bool on = a1 == L"--on"; SetDw(kKey, u->id, on); bool ok = other ? WaitFor([&] { return Running(*u) == on; }, 15000) : Apply(*u, on, true);
        Say(wstring(u->name) + (Running(*u) ? L": running\n" : L": not running\n")); return ok ? 0 : 1;
    }
    CreateMutexW(nullptr, TRUE, L"Local\\UtilMax"); if (GetLastError() == ERROR_ALREADY_EXISTS) { if (other) { DWORD p; GetWindowThreadProcessId(other, &p); AllowSetForegroundWindow(p); PostMessageW(other, WM_APP_OPEN, 0, 0); } return 0; }
    if (HMODULE ux = LoadLibraryW(L"uxtheme.dll")) { typedef int(WINAPI * SAM)(int); if (auto f = (SAM)(void*)GetProcAddress(ux, MAKEINTRESOURCEA(135))) f(1); }
    typedef BOOL(WINAPI * SDA)(HANDLE); if (auto f = (SDA)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")) f((HANDLE)-4);
    WNDCLASSW wc{}; wc.hInstance = hi; wc.lpfnWndProc = Proc; wc.lpszClassName = L"UtilMaxHost"; wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1)); RegisterClassW(&wc); gTaskbar = RegisterWindowMessageW(L"TaskbarCreated");
    gWnd = CreateWindowExW(WS_EX_TOOLWINDOW, L"UtilMaxHost", L"UtilMax", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, hi, nullptr);
    gNid.cbSize = sizeof gNid; gNid.hWnd = gWnd; gNid.uID = 1; gNid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; gNid.uCallbackMessage = WM_TRAY; int n = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem());
    gNid.hIcon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, n, n, 0); if (!gNid.hIcon) gNid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy(gNid.szTip, L"UtilMax"); Shell_NotifyIconW(NIM_ADD, &gNid);
    SetStr(kKey, L"ExePath", Here() + L"UtilMax.exe");   // for the settings window
    for (auto& u : Utils()) { DWORD v; if (!GetDw(kKey, u.id, v)) { v = Running(u); SetDw(kKey, u.id, v); } gSeen.push_back((int)v); if (v && u.atStart && !Running(u)) ApplyLater(u, true, false); }
    CloseHandle(CreateThread(nullptr, 0, [](LPVOID) -> DWORD {
        HKEY k; if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_NOTIFY, &k)) return 0;
        HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        while (!RegNotifyChangeKeyValue(k, FALSE, REG_NOTIFY_CHANGE_LAST_SET, e, TRUE)) { WaitForSingleObject(e, INFINITE); Sleep(60); PostMessageW(gWnd, WM_APP_CHANGED, 0, 0); }
        return 0; }, nullptr, 0, nullptr));
    SetTimer(gWnd, 1, 8000, [](HWND h, UINT, UINT_PTR i, DWORD) { KillTimer(h, i); SetProcessWorkingSetSize(GetCurrentProcess(), SIZE_T(-1), SIZE_T(-1)); });
    if (a1 != L"--tray") OpenWindow();
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}

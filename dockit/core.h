// DockIt's insides: settings, pictures, pins, layout and drawing. The windows and what they do are in dockit.cpp.
#pragma once
#include "../common/draw.h"
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <propsys.h>
#include <dwmapi.h>
#include <commdlg.h>
#include <map>
#include <memory>

static HINSTANCE gInst;
static HWND gCtl;                       // hidden: timers, shell hook, hotkey, settings
static bool gQuiet;                     // --render / --selftest: nothing on screen, nothing saved
enum { WM_APP_CFG = WM_APP + 1, WM_APP_ICONS, WM_APP_SHOW, WM_APP_TRAY, WM_APP_PINS };   // WM_APP_PINS: pins.tsv was changed elsewhere (the settings window)
enum { T_SCAN = 1, T_POLL, T_LEAVE, T_FRAME, T_LAYOUT, T_TRIM, T_EDGE, T_SNAP };

static wstring Lower(wstring s) { CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
static wstring Env(const wchar_t* s) { wchar_t b[1024]; ExpandEnvironmentStringsW(s, b, 1024); return b; }
static bool Starts(const wstring& s, const wstring& p) { return s.compare(0, p.size(), p) == 0; }
static wstring FileName(const wstring& p) { size_t i = p.find_last_of(L"\\/"); return i == wstring::npos ? p : p.substr(i + 1); }
static wstring DirOf(const wstring& p) { size_t i = p.find_last_of(L"\\/"); return i == wstring::npos ? L"" : p.substr(0, i); }
static wstring Ext(const wstring& p) { wstring f = FileName(p); size_t i = f.rfind(L'.'); return i == wstring::npos ? L"" : Lower(f.substr(i)); }
static wstring Stem(const wstring& p) { wstring f = FileName(p); size_t i = f.rfind(L'.'); return i == wstring::npos || !i ? f : f.substr(0, i); }

// ================================================================ settings
struct Cfg { int edge, align, hide, icon, gap, offset, opacity, theme, hover, mag, launch, puff, labels, shadows, dots, locked, screens, hotkey, push, tray, stretch, margin, reflect, snap; } gCfg;
enum { E_BOTTOM, E_TOP, E_LEFT, E_RIGHT };
enum { H_DODGE, H_AUTO, H_TOP, H_RESERVE };
enum { HV_NONE, HV_MAGNIFY, HV_BOUNCE, HV_GLOW };
enum { L_NONE, L_BOUNCE, L_RIPPLE };
static const wchar_t* kKey = L"Software\\DockIt";
static const struct { const wchar_t* name; int Cfg::*f; int def, lo, hi; } kCfg[] = {
    {L"Edge", &Cfg::edge, E_BOTTOM, 0, 3},        // bottom, top, left, right
    {L"Align", &Cfg::align, 1, 0, 2},             // start, centre, end
    {L"Hide", &Cfg::hide, H_DODGE, 0, 3},         // when an app fills the screen, always, never, never + windows stop above it
    {L"IconSize", &Cfg::icon, 36, 20, 96},        // at 100 % scaling; made smaller when they wouldn't fit
    {L"Gap", &Cfg::gap, 8, 0, 32},
    {L"Offset", &Cfg::offset, 8, 0, 64},          // distance from the screen edge
    {L"Opacity", &Cfg::opacity, 90, 5, 100},      // the bar's, in %: barely see-through
    {L"Theme", &Cfg::theme, 0, 0, 4},             // Night, Light, Clear, Pulse, Accent
    {L"Hover", &Cfg::hover, HV_MAGNIFY, 0, 3},    // none, magnify, bounce, glow
    {L"Magnify", &Cfg::mag, 160, 110, 250},       // the hovered icon's size in %
    {L"Launch", &Cfg::launch, L_BOUNCE, 0, 2},    // none, bounce, ripple
    {L"RemovePuff", &Cfg::puff, 1, 0, 1},
    {L"Labels", &Cfg::labels, 1, 0, 1},
    {L"Shadows", &Cfg::shadows, 1, 0, 1},
    {L"Dots", &Cfg::dots, 1, 0, 1},               // a dot under open apps
    {L"Locked", &Cfg::locked, 0, 0, 1},
    {L"Screens", &Cfg::screens, 0, 0, 1},         // every screen, main screen only
    {L"Hotkey", &Cfg::hotkey, 1, 0, 1},           // Ctrl+Alt+Space shows the dock
    {L"EdgePush", &Cfg::push, 1, 0, 1},           // push the mouse against the edge to show it
    {L"Tray", &Cfg::tray, 1, 0, 1},               // an icon in the system tray, for the settings
    {L"Stretch", &Cfg::stretch, 1, 0, 1},         // the bar fills the width, icons spread out evenly
    {L"Margin", &Cfg::margin, 19, 0, 400},        // and leaves this much at the sides (19 = 24 px at 125 %)
    {L"Reflection", &Cfg::reflect, 0, 0, 100},    // a mirror image under the icons, this strong in %; 0 = none
    {L"Snap", &Cfg::snap, 1, 0, 1},               // drag an app to a screen edge to open it there (snap.h)
};
static void LoadCfg() {
    for (auto& c : kCfg) {
        DWORD v = c.def, n = sizeof v;
        if (RegGetValueW(HKEY_CURRENT_USER, kKey, c.name, RRF_RT_REG_DWORD, nullptr, &v, &n)) v = c.def;
        wchar_t e[16]; if (GetEnvironmentVariableW((wstring(L"DOCKIT_") + c.name).c_str(), e, 16)) v = _wtoi(e);   // for trying things out: DOCKIT_Theme=1
        gCfg.*(c.f) = std::min(std::max((int)v, c.lo), c.hi);
    }
}
static void SetCfg(int Cfg::*f, int v) {   // the watch thread sees the change and applies it
    for (auto& c : kCfg) if (c.f == f) { DWORD d = v; RegSetKeyValueW(HKEY_CURRENT_USER, kKey, c.name, REG_DWORD, &d, 4); }
}

struct Theme { const wchar_t* name; uint32_t top, bottom, border, ink, label; };   // ARGB; the bar's alpha comes from Opacity. One flat colour (top = bottom), like a Mac dock
static const Theme kThemes[] = {
    {L"Night", 0xFF000000, 0xFF000000, 0x40FFFFFF, 0xFFF1F2F5, 0xF01B1C20},
    {L"Light", 0xFFF2F2F5, 0xFFF2F2F5, 0x90FFFFFF, 0xFF1D1F24, 0xF4F7F8FA},
    {L"Clear", 0x00000000, 0x00000000, 0x00000000, 0xFFF1F2F5, 0xE61B1C20},
    {L"Pulse", 0xFF000000, 0xFF000000, 0xFF46484E, 0xFFEDEEF0, 0xF4000000},     // like the Pulse widgets' cards
    {L"Accent", 0, 0, 0x46FFFFFF, 0xFFF4F5F7, 0xF01B1C20},                      // Windows' accent colour, darkened
};
static Theme CurTheme() {
    Theme t = kThemes[gCfg.theme];
    if (gCfg.theme == 4) {
        DWORD c = 0xFF0A84FF, n = 4, raw;
        if (!RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", RRF_RT_REG_DWORD, nullptr, &raw, &n))
            c = 0xFF000000 | (raw & 0xFF) << 16 | (raw & 0xFF00) | (raw >> 16 & 0xFF);   // stored as ABGR
        auto dark = [&](float k) { return 0xFF000000 | uint32_t((c >> 16 & 255) * k) << 16 | uint32_t((c >> 8 & 255) * k) << 8 | uint32_t((c & 255) * k); };
        t.top = t.bottom = dark(0.55f);
    }
    return t;
}

// ================================================================ pins
struct Win { HWND h; wstring exe, id; double seen = 0; };   // an open app window: its program and app id (both lower case)
struct Pin {
    wstring name, target, args, icon, dir;
    std::map<int, Img> pic;              // by size
    uint32_t tint = 0xFFFFFFFF;          // the icon's main colour, for the glow
    std::vector<HWND> wins;
    double hop = -9, launch = -9; int hops = 1; bool alert = false;
    bool Sep() const { return target == L"|"; }
    bool Flow() const { return target.compare(0, 9, L"workflow:") == 0; }   // a workflow pin: runs steps (see RunWorkflow)
};
typedef std::shared_ptr<Pin> PinP;
static std::vector<PinP> gPins;
static PinP gGone; static int gGoneAt; static double gGoneTill;   // the last one removed, for Undo

static wstring DataDir() {
    PWSTR p; wstring s; if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) { s = p; CoTaskMemFree(p); }
    s += L"\\DockIt"; CreateDirectoryW(s.c_str(), nullptr); return s;
}
static std::string U8(const wstring& w) { int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr); std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr); return s; }
static wstring U16(const std::string& s) { int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0); wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w; }

static wstring PinLine(const Pin& p) {
    auto c = [](wstring s) { for (auto& ch : s) if (ch == L'\t' || ch == L'\n' || ch == L'\r') ch = L' '; return s; };
    return c(p.name) + L"\t" + c(p.target) + L"\t" + c(p.args) + L"\t" + c(p.icon) + L"\t" + c(p.dir);
}
static PinP ParsePin(const wstring& line) {
    std::vector<wstring> f(1);
    for (wchar_t ch : line) if (ch == L'\t') f.emplace_back(); else if (ch != L'\r') f.back() += ch;
    f.resize(std::max<size_t>(5, f.size())); if (f[1].empty()) return nullptr;
    auto p = std::make_shared<Pin>(); p->name = f[0]; p->target = f[1]; p->args = f[2]; p->icon = f[3]; p->dir = f[4]; return p;
}
static void SavePins() {
    if (gQuiet) return;
    std::string out; for (auto& p : gPins) out += U8(PinLine(*p)) + "\n";
    wstring f = DataDir() + L"\\pins.tsv", t = f + L".new";   // written beside it, then swapped in: never half a file
    HANDLE h = CreateFileW(t.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return;
    DWORD n = 0; BOOL ok = WriteFile(h, out.data(), (DWORD)out.size(), &n, nullptr); CloseHandle(h);
    if (ok && n == out.size()) MoveFileExW(t.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING);
}

static wstring RegStr(HKEY root, const wchar_t* key, const wstring& name) {
    DWORD n = 0; if (RegGetValueW(root, key, name.c_str(), RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, nullptr, &n) || n < 2) return L"";
    wstring s(n / 2, 0); if (RegGetValueW(root, key, name.c_str(), RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, &s[0], &n)) return L"";
    s.resize(wcslen(s.c_str())); return s;
}
// The pins of a Winstep Nexus dock on this PC, if there is one (read only: Nexus itself isn't touched).
static std::vector<PinP> NexusPins() {
    std::vector<PinP> v; const wchar_t* k = L"Software\\WinSTEP2000\\NeXuS\\Docks";
    for (int i = 0; i < 200; i++) {
        wstring n = std::to_wstring(i), path = RegStr(HKEY_CURRENT_USER, k, L"1Path" + n), label = RegStr(HKEY_CURRENT_USER, k, L"1Label" + n);
        if (path.empty()) continue;   // clocks, meters and other built-in things
        auto p = std::make_shared<Pin>(); p->name = label.empty() ? Stem(path) : label; p->target = path;
        p->args = RegStr(HKEY_CURRENT_USER, k, L"1Arg" + n); p->dir = RegStr(HKEY_CURRENT_USER, k, L"1StartPath" + n);
        size_t a = p->args.find_first_not_of(L' '); p->args = a == wstring::npos ? L"" : p->args.substr(a);
        wstring ic = RegStr(HKEY_CURRENT_USER, k, L"1IconPath" + n);
        if (!ic.empty() && Lower(ic) != Lower(path) && GetFileAttributesW(ic.c_str()) != INVALID_FILE_ATTRIBUTES) p->icon = ic;
        v.push_back(p);
    }
    return v;
}
static PinP PinFromItem(IShellItem* it);
// ---------------------------------------------------------------- workflow pins
// A pin whose target is "workflow:<id>" runs the steps in %APPDATA%\DockIt\workflows\<id>.tsv, in order, one per line:
//   open <TAB> app, file, folder or link <TAB> arguments    (doesn't wait for it)
//   run  <TAB> command line                                 (in a hidden command prompt; waits until it ends)
//   wait <TAB> seconds
static wstring WorkflowFile(const wstring& id) { wstring d = DataDir() + L"\\workflows"; CreateDirectoryW(d.c_str(), nullptr); return d + L"\\" + id + L".tsv"; }
static void RunWorkflow(const wstring& file) {   // on a thread of its own, COM started
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return;
    std::string s(GetFileSize(h, nullptr), 0); DWORD n = 0; ReadFile(h, &s[0], (DWORD)s.size(), &n, nullptr); CloseHandle(h);
    wstring l; for (wchar_t c : U16(s) + L"\n") {
        if (c != L'\n') { if (c != L'\r') l += c; continue; }
        std::vector<wstring> f(1); for (wchar_t ch : l) if (ch == L'\t') f.emplace_back(); else f.back() += ch; f.resize(std::max<size_t>(3, f.size())); l.clear();
        if (f[0] == L"open" && !f[1].empty()) {
            SHELLEXECUTEINFOW si{}; si.cbSize = sizeof si; si.fMask = SEE_MASK_NOASYNC; si.lpFile = f[1].c_str(); si.lpParameters = f[2].empty() ? nullptr : f[2].c_str(); si.nShow = SW_SHOWNORMAL;
            AllowSetForegroundWindow(ASFW_ANY); ShellExecuteExW(&si);
        } else if (f[0] == L"run" && !f[1].empty()) {
            wstring cmd = L"cmd.exe /d /s /c \"" + f[1] + L"\""; STARTUPINFOW st{}; st.cb = sizeof st; PROCESS_INFORMATION pi{};
            if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &st, &pi)) { WaitForSingleObject(pi.hProcess, INFINITE); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
        } else if (f[0] == L"wait") Sleep(DWORD(std::max(0.0, std::min(3600.0, _wtof(f[1].c_str()))) * 1000));
    }
}
static void LoadPins() {
    gPins.clear();
    HANDLE h = CreateFileW((DataDir() + L"\\pins.tsv").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        std::string s(GetFileSize(h, nullptr), 0); DWORD n; ReadFile(h, &s[0], (DWORD)s.size(), &n, nullptr); CloseHandle(h);
        wstring w = U16(s), l; for (wchar_t c : w + L"\n") if (c == L'\n') { if (auto p = ParsePin(l)) gPins.push_back(p); l.clear(); } else l += c;
        return;   // an emptied dock stays empty
    }
    gPins = NexusPins();
    if (gPins.empty()) {   // otherwise start with what's pinned to the taskbar
        PWSTR ad; if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &ad))) {
            wstring d = wstring(ad) + L"\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar\\"; CoTaskMemFree(ad);
            WIN32_FIND_DATAW fd; HANDLE f = FindFirstFileW((d + L"*.lnk").c_str(), &fd);
            if (f != INVALID_HANDLE_VALUE) { do { IShellItem* it = nullptr; if (SUCCEEDED(SHCreateItemFromParsingName((d + fd.cFileName).c_str(), nullptr, IID_IShellItem, (void**)&it))) { if (auto p = PinFromItem(it)) gPins.push_back(p); it->Release(); } } while (FindNextFileW(f, &fd)); FindClose(f); }
        }
    }
    SavePins();
}

// ---------------------------------------------------------------- icons
static Img FromHbitmap(HBITMAP b) {
    BITMAP bm; GetObjectW(b, sizeof bm, &bm); Img o(bm.bmWidth, bm.bmHeight);
    BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), o.w, -o.h, 1, 32, BI_RGB};
    HDC dc = GetDC(nullptr); GetDIBits(dc, b, 0, o.h, o.px.data(), &bi, DIB_RGB_COLORS); ReleaseDC(nullptr, dc); return o;
}
static Img FromIcon(HICON ic) {
    ICONINFO ii; if (!GetIconInfo(ic, &ii)) return Img();
    Img c = FromHbitmap(ii.hbmColor ? ii.hbmColor : ii.hbmMask); bool alpha = false; for (auto p : c.px) if (p >> 24) { alpha = true; break; }
    if (!alpha) { Img m = FromHbitmap(ii.hbmMask); for (size_t i = 0; i < c.px.size() && i < m.px.size(); i++) c.px[i] = (m.px[i] & 0xFFFFFF) ? 0 : (c.px[i] | 0xFF000000); }
    else for (auto& p : c.px) p = Pre(p);
    if (ii.hbmColor) DeleteObject(ii.hbmColor); if (ii.hbmMask) DeleteObject(ii.hbmMask); return c;
}
static Img FromFile(const wstring& f) {
    Gdiplus::Bitmap b(f.c_str()); if (b.GetLastStatus() != Gdiplus::Ok || !b.GetWidth() || b.GetWidth() > 8192 || b.GetHeight() > 8192) return Img();
    Img o(b.GetWidth(), b.GetHeight()); Gdiplus::BitmapData d; Gdiplus::Rect r(0, 0, o.w, o.h);
    d.Width = o.w; d.Height = o.h; d.Stride = o.w * 4; d.PixelFormat = PixelFormat32bppPARGB; d.Scan0 = o.px.data();
    if (b.LockBits(&r, Gdiplus::ImageLockModeRead | Gdiplus::ImageLockModeUserInputBuf, PixelFormat32bppPARGB, &d) != Gdiplus::Ok) return Img();
    b.UnlockBits(&d); return o;
}
static Img FromExe(const wstring& f, int idx) {
    HICON h = nullptr; UINT id; if (PrivateExtractIconsW(f.c_str(), idx, 256, 256, &h, &id, 1, 0) < 1 || !h) return Img();
    Img o = FromIcon(h); DestroyIcon(h); return o;
}
// Cuts empty space off, so icons that come small in a big frame are as large as the rest, and makes it square.
static Img Trim(const Img& s) {
    int l = s.w, t = s.h, r = -1, b = -1;
    for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) if (s.px[size_t(y) * s.w + x] >> 24 > 12) { l = std::min(l, x); r = std::max(r, x); t = std::min(t, y); b = std::max(b, y); }
    if (r < 0) return s;
    int w = r - l + 1, h = b - t + 1, n = std::max(w, h), pad = std::max(0, int(n * .02f)); n += 2 * pad;
    Img o(n, n); int ox = (n - w) / 2, oy = (n - h) / 2;
    for (int y = 0; y < h; y++) memcpy(&o.px[size_t(y + oy) * n + ox], &s.px[size_t(y + t) * s.w + l], size_t(w) * 4);
    return o;
}
static Img FlowTile() {   // a workflow pin's face until it is given an icon: a bolt on indigo
    Img o(256, 256); Surf s{o.w, o.h, o.px.data()}; Box(s, 8, 8, 240, 240, 56, 0xFF5E5CE6, 0xFF5E5CE6, 0);
    using namespace Gdiplus; Bitmap bm(o.w, o.h, o.w * 4, PixelFormat32bppPARGB, (BYTE*)o.px.data()); Graphics g(&bm); g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    FontFamily fl(L"Segoe Fluent Icons"), md(L"Segoe MDL2 Assets"); Font f(fl.IsAvailable() ? &fl : &md, 128, FontStyleRegular, UnitPixel);
    StringFormat sf; sf.SetAlignment(StringAlignmentCenter); sf.SetLineAlignment(StringAlignmentCenter); SolidBrush br(Color(255, 255, 255, 255));
    g.DrawString(L"\uE945", -1, &f, RectF(0, 0, 256, 256), &sf, &br); return o;
}
static Img LoadPic(const Pin& p) {
    Img o;
    if (!p.icon.empty()) {
        wstring f = p.icon; int idx = 0; size_t c = f.rfind(L',');
        if (c != wstring::npos && c > 2 && f.find_first_not_of(L"-0123456789 ", c + 1) == wstring::npos) { idx = _wtoi(f.c_str() + c + 1); f = f.substr(0, c); }
        wchar_t x[MAX_PATH]; if (ExpandEnvironmentStringsW(f.c_str(), x, MAX_PATH)) f = x;
        wstring e = Ext(f); if (e == L".exe" || e == L".dll" || e == L".ico" || e == L".icl") o = FromExe(f, idx); else o = FromFile(f);
    }
    if (!o.w && p.Flow()) return FlowTile();
    if (!o.w && Ext(p.target) == L".exe") o = FromExe(p.target, 0);   // (the shell puts icons that only come small in a frame)
    if (!o.w) {
        IShellItemImageFactory* fac = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(p.target.c_str(), nullptr, IID_IShellItemImageFactory, (void**)&fac))) {
            HBITMAP b = nullptr; SIZE sz{256, 256};
            if (SUCCEEDED(fac->GetImage(sz, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &b)) && b) {
                o = FromHbitmap(b); DeleteObject(b);
                bool alpha = false; for (auto q : o.px) if (q >> 24) { alpha = true; break; }
                if (!alpha) for (auto& q : o.px) q |= 0xFF000000;
                else for (auto& q : o.px) { uint32_t a = q >> 24; if ((q >> 16 & 255) > a || (q >> 8 & 255) > a || (q & 255) > a) { q = Pre(q); } }   // some come not premultiplied
            }
            fac->Release();
        }
    }
    if (!o.w) {   // gone or a web address: the plain icon Windows has for it
        SHSTOCKICONINFO si{sizeof si}; if (SUCCEEDED(SHGetStockIconInfo(p.target.find(L"://") != wstring::npos ? SIID_WORLD : SIID_APPLICATION, SHGSI_ICON | SHGSI_LARGEICON, &si))) { o = FromIcon(si.hIcon); DestroyIcon(si.hIcon); }
    }
    return o.w ? Trim(o) : Img(1, 1);
}
static uint32_t MainColour(const Img& s) {
    double r = 0, g = 0, b = 0, w = 0;
    for (size_t i = 0; i < s.px.size(); i += 7) { uint32_t p = s.px[i]; int R = p >> 16 & 255, G = p >> 8 & 255, B = p & 255, hi = std::max(R, std::max(G, B)), lo = std::min(R, std::min(G, B)); if (p >> 24 < 200) continue; double k = (hi - lo) + 1; r += R * k; g += G * k; b += B * k; w += k; }
    if (w <= 0) return 0xFFFFFFFF;
    r /= w; g /= w; b /= w; double hi = std::max(r, std::max(g, b)), up = hi > 0 ? 235 / hi : 1; return 0xFF000000 | uint32_t(r * up) << 16 | uint32_t(g * up) << 8 | uint32_t(b * up);
}
static void MakePics(Pin& p, const std::vector<int>& sizes, bool shadow, std::map<int, Img>& out, uint32_t& tint) {
    if (p.Sep()) return;
    Img src = LoadPic(p); tint = MainColour(src); for (int s : sizes) out[s] = Finish(src, s, shadow);
}
struct IconJob { std::vector<PinP> pins; std::vector<Pin> what; std::vector<int> sizes; bool shadow; std::vector<std::map<int, Img>> out; std::vector<uint32_t> tint; int gen; };
static int gIconGen;
static DWORD WINAPI IconThread(LPVOID a) {   // off the main thread: the first load of a cold icon can take a while
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IconJob* j = (IconJob*)a; j->out.resize(j->pins.size()); j->tint.assign(j->pins.size(), 0xFFFFFFFF);
    for (size_t i = 0; i < j->pins.size(); i++) MakePics(j->what[i], j->sizes, j->shadow, j->out[i], j->tint[i]);
    CoUninitialize(); if (!PostMessageW(gCtl, WM_APP_ICONS, 0, (LPARAM)j)) delete j; return 0;
}

// ---------------------------------------------------------------- which windows belong to which pin
static const PROPERTYKEY kAppId = {{0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};
// Chrome's id for a web app's windows, as Chrome builds it: parts longer than 20 letters keep their first and last 10.
static wstring ChromeAppId(const wstring& args) {
    auto val = [&](const wchar_t* k) { wstring s; size_t i = args.find(k); if (i == wstring::npos) return s; i += wcslen(k); wchar_t end = L' '; if (i < args.size() && args[i] == L'"') { end = L'"'; i++; } while (i < args.size() && args[i] != end) s += args[i++]; return s; };
    wstring id = val(L"--app-id="), prof = val(L"--profile-directory="); if (id.empty()) return L"";
    id = L"_crx_" + id; if (id.size() > 20) id = id.substr(0, 10) + id.substr(id.size() - 10);
    prof.erase(std::remove(prof.begin(), prof.end(), L' '), prof.end());
    return Lower(L"." + id + (prof.empty() || prof == L"Default" ? L"" : L".userdata." + prof));
}
// 2: that app for sure, 1: looks like it (a launcher's window), 0: no
static int Match(const Pin& p, const Win& w) {
    if (p.Flow()) return 0;   // a workflow has no windows of its own
    wstring t = Lower(p.target);
    if (Starts(t, L"shell:appsfolder\\")) {
        wstring id = t.substr(17); if (id == w.id) return 2;
        return Ext(id) == L".exe" && FileName(id) == FileName(w.exe);   // desktop apps can be listed there by their path
    }
    wstring web = ChromeAppId(p.args);
    if (!web.empty()) return w.id.find(web) != wstring::npos ? 2 : 0;
    if (w.id.find(L"_crx_") != wstring::npos) return 0;            // a web app isn't its browser
    if (t == w.exe) return 2;
    size_t ps = Lower(p.args).find(L"--processstart ");                 // Squirrel apps (Discord): Update.exe starts the real one
    if (ps != wstring::npos) { wstring e = Lower(p.args.substr(ps + 15)); e = e.substr(0, e.find(L' ')); e.erase(std::remove(e.begin(), e.end(), L'"'), e.end()); return e == FileName(w.exe) && Starts(w.exe, DirOf(t) + L"\\"); }
    if (Ext(t) != L".exe") return 0;
    wstring d = DirOf(t) + L"\\", win = L"c:\\windows\\";              // launchers whose window is another program in their folder (Steam)
    return std::count(d.begin(), d.end(), L'\\') >= 3 && !Starts(d, win) && Starts(w.exe, d);
}
static std::map<HWND, Win> gWinCache;
static bool IsAppWindow(HWND h) {
    if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return false;
    LONG ex = GetWindowLongW(h, GWL_EXSTYLE);
    if ((ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) && !(ex & WS_EX_APPWINDOW)) return false;
    int cl = 0; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cl, sizeof cl); return !cl && GetWindowTextLengthW(h) > 0;
}
static Win Describe(HWND h) {
    // (a new window is looked at again in its first seconds: web apps get their id a moment after they open)
    auto f = gWinCache.find(h); double seen = f == gWinCache.end() ? Now() : f->second.seen;
    if (f != gWinCache.end() && Now() - seen > 4) return f->second;
    Win w; w.h = h; w.seen = seen; DWORD pid; GetWindowThreadProcessId(h, &pid);
    typedef HRESULT(WINAPI * GPS)(HWND, REFIID, void**);
    static GPS gps = (GPS)(void*)GetProcAddress(GetModuleHandleW(L"shell32.dll"), "SHGetPropertyStoreForWindow");
    IPropertyStore* ps = nullptr;
    if (gps && SUCCEEDED(gps(h, IID_IPropertyStore, (void**)&ps))) { PROPVARIANT v; PropVariantInit(&v); if (SUCCEEDED(ps->GetValue(kAppId, &v)) && v.vt == VT_LPWSTR && v.pwszVal) w.id = Lower(v.pwszVal); PropVariantClear(&v); ps->Release(); }
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t b[1024]; DWORD n = 1024; if (QueryFullProcessImageNameW(p, 0, b, &n)) w.exe = Lower(b);
        typedef LONG(WINAPI * GAI)(HANDLE, UINT32*, PWSTR);
        static GAI gai = (GAI)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetApplicationUserModelId");
        UINT32 m = 1024; if (w.id.empty() && gai && gai(p, &m, b) == 0) w.id = Lower(b);
        CloseHandle(p);
    }
    gWinCache[h] = w; return w;
}

// ================================================================ docks (one per screen)
struct Cell { float u, size, rest; };   // centre along the edge, drawn size, and the centre without magnifying
struct Dock {
    RECT mon{}, area{}; float s = 1; HWND h = nullptr, edge = nullptr;
    int W = 0, H = 0; HDC dc = nullptr; HBITMAP bmp = nullptr, old = nullptr; uint32_t* bits = nullptr;
    int base = 40, maxs = 64; float gap = 8, pad = 8, off = 8;
    bool want = true, over = false, forced = false, covered = false, full = false, appbar = false, shown = false, dirty = true;
    float slide = 0, mag = 0, mu = 0; double hold = 0, ripple = -9; float ripU = 0; int hot = -1, lastHot = -1;
    std::vector<float> slot; int dropAt = -1, dropOn = -1; float glow = 0;
    wstring labelOf; Img label; RECT undo{};
    bool Horz() const { return gCfg.edge == E_BOTTOM || gCfg.edge == E_TOP; }
    int Len() const { return Horz() ? W : H; }
};
static std::vector<std::unique_ptr<Dock>> gDocks;
static int gDrag = -1;               // the pin being dragged along or off the dock
static bool gMenu;                   // a menu is open: docks stay
static double gLast;

static float SepWidth(const Dock& d) { return d.base * .4f; }
static float RestLen(const Dock& d) {
    float t = 0; for (size_t i = 0; i < gPins.size(); i++) if ((int)i != gDrag) t += gPins[i]->Sep() ? SepWidth(d) : d.base + d.gap;
    for (float g : d.slot) t += g; return t;
}
static float RestStart(const Dock& d, float len) {
    float m = d.off + d.pad; return gCfg.stretch || gCfg.align == 1 ? (d.Len() - len) / 2 : gCfg.align == 0 ? m : d.Len() - len - m;
}
// Where every icon is right now. Icons near the mouse grow; the point under the mouse stays put, so nothing runs away.
static std::vector<Cell> Layout(const Dock& d, float* from = nullptr, float* to = nullptr) {
    size_t n = gPins.size(); std::vector<Cell> c(n); float len = RestLen(d), start = RestStart(d, len), x = start;
    float M = gCfg.hover == HV_MAGNIFY ? float(d.maxs) / d.base : 1; std::vector<float> w0(n), w1(n), g(n + 1);
    for (size_t i = 0; i <= n; i++) g[i] = i < d.slot.size() ? d.slot[i] : 0;
    for (size_t i = 0; i < n; i++) {
        x += g[i]; w0[i] = (int)i == gDrag ? 0 : gPins[i]->Sep() ? SepWidth(d) : d.base + d.gap; c[i].rest = x + w0[i] / 2; x += w0[i];
        float k = std::fabs(d.mu - c[i].rest) / (d.base + d.gap) / 2.6f, sc = k < 1 ? 1 + (M - 1) * .5f * (1 + std::cos(3.14159265f * k)) * d.mag : 1;
        c[i].size = gPins[i]->Sep() ? 0 : d.base * sc; w1[i] = w0[i] + ((int)i == gDrag || gPins[i]->Sep() ? 0 : c[i].size - d.base);
    }
    float r = start, e = start, shift = 0; bool found = d.mu <= start || d.mag <= 0;   // the magnified place of the mouse point
    for (size_t i = 0; i < n && !found; i++) {
        if (d.mu < r + g[i]) { shift = r - e; found = true; break; } r += g[i]; e += g[i];
        if (d.mu < r + w0[i]) { shift = d.mu - (e + (d.mu - r) / w0[i] * w1[i]); found = true; break; } r += w0[i]; e += w1[i];
    }
    if (!found) shift = r - e;
    e = start + shift; if (from) *from = e;
    for (size_t i = 0; i < n; i++) { e += g[i]; c[i].u = e + w1[i] / 2; e += w1[i]; }
    if (to) *to = e + g[n]; return c;
}
// From (along the edge, away from the edge) to window pixels.
static void At(const Dock& d, float u, float v, float& x, float& y) {
    switch (gCfg.edge) { case E_BOTTOM: x = u; y = d.H - v; break; case E_TOP: x = u; y = v; break; case E_LEFT: x = v; y = u; break; default: x = d.W - v; y = u; }
}
static float Thick(const Dock& d) { return d.base + 2 * d.pad; }
static int HitPin(const Dock& d, POINT p) {
    float u = float(d.Horz() ? p.x : p.y), v = float(gCfg.edge == E_BOTTOM ? d.H - p.y : gCfg.edge == E_TOP ? p.y : gCfg.edge == E_LEFT ? p.x : d.W - p.x);
    auto c = Layout(d); for (size_t i = 0; i < c.size(); i++) { float hw = (gPins[i]->Sep() ? SepWidth(d) : c[i].size + d.gap) / 2; if ((int)i != gDrag && std::fabs(u - c[i].u) <= hw && v <= d.off + d.pad + std::max(c[i].size, (float)d.base) + d.pad) return (int)i; }
    return -1;
}
static int DropSlot(const Dock& d, float u) {   // before which pin something dropped at u would land
    auto same = [](int i) { return gDrag >= 0 && i == gDrag + 1 ? gDrag : i; };   // (either side of a dragged pin's old place is that place)
    float x = RestStart(d, RestLen(d)); for (size_t i = 0; i < gPins.size(); i++) {
        if (i < d.slot.size()) x += d.slot[i]; if ((int)i == gDrag) continue;
        float w = gPins[i]->Sep() ? SepWidth(d) : d.base + d.gap; if (u < x + w / 2) return same((int)i);
        x += w; }
    return same((int)gPins.size());
}

static float Hop(double t, double each, int n) { return t < 0 || t >= each * n ? 0 : float(std::fabs(std::sin(3.14159265 * t / each)) * std::pow(.62, std::floor(t / each))); }

static void Paint(Dock& d, Surf& f, double now) {
    std::fill(f.px, f.px + size_t(f.w) * f.h, 0u);
    Theme th = CurTheme(); float from, to; auto c = Layout(d, &from, &to);
    float e = 1 - (1 - d.slide) * (1 - d.slide), away = (1 - e) * (d.off + Thick(d) + d.base);
    float v0 = d.off - away, vi = v0 + d.pad, op = gCfg.opacity / 100.f;
    // the bar
    float a0 = from - d.pad + d.gap / 2, a1 = to + d.pad - d.gap / 2; if (gPins.empty()) { a0 -= d.base * 1.5f; a1 += d.base * 1.5f; }
    float x0, y0, x1, y1; At(d, a0, v0, x0, y0); At(d, a1, v0 + Thick(d), x1, y1); if (x1 < x0) std::swap(x0, x1); if (y1 < y0) std::swap(y0, y1);
    if (gCfg.theme == 2) Box(f, x0, y0, x1 - x0, y1 - y0, Thick(d) * .3f, 0x02000000, 0x02000000, 0);   // Clear: just enough to catch the mouse
    else { Box(f, x0, y0, x1 - x0, y1 - y0, Thick(d) * .3f, th.top, th.bottom, 0, op); Box(f, x0, y0, x1 - x0, y1 - y0, Thick(d) * .3f, 0, 0, th.border, std::min(1.f, op + .2f)); }
    // the click's ripple, kept inside the bar
    double rt = (now - d.ripple) / .55;
    if (rt >= 0 && rt < 1) {
        float cx, cy, R = float(rt) * d.base * 3.2f, wd = d.base * .35f; At(d, d.ripU, v0 + Thick(d) / 2, cx, cy);
        for (int j = std::max(0, int(y0) + 1); j < std::min(f.h, int(y1) - 1); j++) for (int i = std::max(int(x0) + 4, int(cx - R - wd)); i < std::min(int(x1) - 4, int(cx + R + wd)); i++) {
            float k = 1 - std::fabs(std::hypot(i - cx, j - cy) - R) / wd; if (k > 0 && i >= 0 && i < f.w && (f.px[size_t(j) * f.w + i] >> 24)) Over(f.px[size_t(j) * f.w + i], Pre(th.ink, .34f * k * float(1 - rt))); }
    }
    for (size_t i = 0; i < gPins.size(); i++) {
        if ((int)i == gDrag) continue; Pin& p = *gPins[i]; float x, y;
        if (p.Sep()) { float ax, ay, bx, by; At(d, c[i].u - .5f, vi + d.base * .14f, ax, ay); At(d, c[i].u + std::max(1.f, d.s) - .5f, vi + d.base * .86f, bx, by); if (bx < ax) std::swap(ax, bx); if (by < ay) std::swap(ay, by); Box(f, std::round(ax), ay, std::max(1.f, std::round(bx - ax)), by - ay, 0, th.ink, th.ink, 0, .28f); continue; }
        float lift = Hop(now - p.hop, .42, p.hops) * d.base * (p.hops > 1 ? .5f : .28f); if (gCfg.launch == L_BOUNCE) lift = std::max(lift, Hop(now - p.launch, .46, 4) * d.base * .55f);
        float sz = c[i].size; if (d.dropOn == (int)i) sz *= 1.14f;
        At(d, c[i].u, vi + sz / 2 + lift, x, y);
        if ((int)i == d.lastHot && d.glow > .01f) Disc(f, x, y, sz * .95f, p.tint, .55f * d.glow, sz * .95f);
        bool rest = std::fabs(sz - d.base) < .3f; auto g = p.pic.find(rest ? d.base : d.maxs);
        if (g == p.pic.end() && !p.pic.empty()) g = std::prev(p.pic.end());   // the right size is still being made
        if (gCfg.reflect && g != p.pic.end()) {   // mirrored at the icon's foot, fading out across the bar below it
            const Img& im = g->second; int n = g->first, m = (im.w - n) / 2, hr = int(d.pad + lift); float k = n / sz, foot = vi + lift;
            for (int r = 0; r < hr; r++) {
                int sy = m + n - 1 - int(r * k); if (sy < m) break;
                float t = 1 - (r + .5f) / hr; uint32_t A = uint32_t(256 * gCfg.reflect / 100.f * t * t);
                for (int q = 0; q < int(sz); q++) {
                    uint32_t px = im.px[size_t(sy) * im.w + m + std::min(n - 1, int((q + .5f) * k))]; if (!px) continue;
                    float rx, ry; At(d, c[i].u - sz / 2 + q + .5f, foot - r - .5f, rx, ry); int X = int(rx), Y = int(ry);
                    if (X >= 0 && Y >= 0 && X < f.w && Y < f.h) Over(f.px[size_t(Y) * f.w + X], Mul(px, A));
                }
            }
        }
        if (g != p.pic.end()) {
            float full = sz * g->second.w / float(g->first), px = x - full / 2, py = y - full / 2;
            if (rest && g->first == d.base) { full = (float)g->second.w; px = std::round(x - full / 2); if (d.slide >= 1 && lift == 0) py = std::round(y - full / 2); }
            Draw(f, g->second, px, py, full, full);
        }
        if (gCfg.dots && (!p.wins.empty() || p.alert)) { float dx, dy; At(d, c[i].u, v0 + d.pad * .42f, dx, dy); Disc(f, dx, dy, std::max(1.6f, 1.9f * d.s), p.alert ? 0xFFFF9F0A : th.ink, .95f); }
    }
    // the hovered app's name, or what was just removed
    bool undo = gGone && now < gGoneTill; wstring want = undo ? L"Removed " + gGone->name + L"     Undo" : d.hot >= 0 && gCfg.labels && gDrag < 0 && !gPins[d.hot]->Sep() ? gPins[d.hot]->name : gPins.empty() ? L"Drop apps here to pin them" : L"";
    if (want != d.labelOf) { d.labelOf = want; d.label = want.empty() ? Img() : Text(want, 14.3f * d.s, th.ink, int(420 * d.s), true); }
    d.undo = {};
    if (d.label.w && d.slide > .6f) {
        float px = 11 * d.s, py = 5 * d.s, w = d.label.w + 2 * px, h = d.label.h + 2 * py, x, y;
        float u = !undo && d.hot >= 0 ? c[d.hot].u : (from + to) / 2, v = v0 + (gPins.empty() ? d.pad : d.pad + (d.hot >= 0 && !undo ? c[d.hot].size : d.base) + d.pad * .9f + 6 * d.s);
        if (gPins.empty()) { At(d, u, v0 + Thick(d) / 2, x, y); x -= w / 2; y -= h / 2; Draw(f, d.label, std::round(x + px), std::round(y + py), (float)d.label.w, (float)d.label.h, .8f); }
        else {
            At(d, u, v, x, y); if (d.Horz()) { x -= w / 2; if (gCfg.edge == E_BOTTOM) y -= h; } else { y -= h / 2; if (gCfg.edge == E_RIGHT) x -= w; }
            x = std::round(std::min(std::max(x, 2.f), f.w - w - 2)); y = std::round(std::min(std::max(y, 2.f), f.h - h - 2));
            Box(f, x, y, w, h, h / 2, th.label, th.label, th.border ? th.border : 0x30FFFFFF); Draw(f, d.label, x + std::round(px), y + std::round(py), (float)d.label.w, (float)d.label.h);
            if (undo) d.undo = {int(x), int(y), int(x + w), int(y + h)};
        }
    }
}

// Zones: your own snap layouts, in place of Windows' snapping.
//   Ctrl+Alt+1..9      put the window you're in into zone 1..9 of the chosen layout, on the screen it is on
//   Win+Arrows         move the window between your zones (Windows' own Win+Arrow snapping is switched off while this runs; with halves
//                      it is asked to do the left and right one, as only windows it snapped itself get into its snap groups):
//                      Left/Right/Up/Down go to the next zone that way; with none there, Up maximizes and Down minimizes (or restores a maximized window)
// Windows that touch are a group, however they got there: point at the border between two and a bar to drag both by appears, stay on its grip for a second and it is a button that swaps them; clicking one brings
// the rest up behind it. While a border is dragged the windows are covered by plain panels with their icons, and take their new size once, at the
// end: many apps (Settings, Explorer, Terminal) tear or jitter when they are resized at every step. Moving one away takes it out. A window put next to one that was resized fills the space that is left.
// (Windows' own snap groups are another thing: it only links windows it snapped itself, by dragging, in Snap Assist or with Win+Left and Win+Right. TaskbarAutohide keeps those together.)
// One exe, nothing else needed. Works on its own; UtilMax only starts and stops it.
//
//   Zones.exe            wait for the keys
//   Zones.exe --quit     close the waiting copy
//   Zones.exe --selftest checks
//
// Zones use the screen's real work area, so with the taskbar hidden by TaskbarAutohide they run the full height.
// Settings: HKCU\Software\Zones: Layout (0 halves, 1 thirds, 2 centre wide 25/50/25, 3 sidebar 30/70, 4 grid 2x2, 5 custom),
// Custom ("x1,y1,x2,y2;..." in percent of the work area, at most 9 zones), Gap (px between windows, default 0), Fill (take the space a resized neighbour left, default 1).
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
#include <propsys.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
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

// ---- windows
static bool Vis(HWND h, RECT* vb) { return IsWindow(h) && DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, vb, sizeof *vb) == S_OK; }
static void SetVisible(HWND h, const RECT& t) {   // visible frame -> t (the invisible resize borders stay outside)
    RECT wr, vb; if (!GetWindowRect(h, &wr) || !Vis(h, &vb)) return;
    SetWindowPos(h, nullptr, t.left + (wr.left - vb.left), t.top + (wr.top - vb.top), (t.right - t.left) + (wr.right - wr.left) - (vb.right - vb.left), (t.bottom - t.top) + (wr.bottom - wr.top) - (vb.bottom - vb.top), SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);   // (async: a hung window holds nothing up)
}
static bool Near(LONG a, LONG b, int tol = 8) { return std::abs((int)(a - b)) <= tol; }
// ---- the group: windows that touch
enum { L = 0, T, R, B };   // sides
static LONG Side(const RECT& r, int s) { return s == L ? r.left : s == T ? r.top : s == R ? r.right : r.bottom; }
static LONG& Side(RECT& r, int s) { return s == L ? r.left : s == T ? r.top : s == R ? r.right : r.bottom; }
// Does b lie against side s of a? gap: the space Zones leaves between windows. (16 px of slack: Terminal and others size themselves in
// whole characters.) They must share half of the shorter side, so two windows that only meet at a corner don't count.
static bool Touch(const RECT& a, const RECT& b, int s, int gap) {
    if (std::abs((int)((s >= R ? 1 : -1) * (Side(b, s ^ 2) - Side(a, s)) - gap)) > 16) return false;
    bool x = s == L || s == R; LONG a1 = x ? a.top : a.left, a2 = x ? a.bottom : a.right, b1 = x ? b.top : b.left, b2 = x ? b.bottom : b.right;
    return (std::min(a2, b2) - std::max(a1, b1)) * 2 >= std::min(a2 - a1, b2 - b1);
}
struct Win { HWND h; RECT v; };
static int Gap() { return (int)Dw(L"Gap", 0); }
static bool Usable(HWND h, RECT* v) {
    LONG_PTR st = GetWindowLongPtrW(h, GWL_STYLE), ex = GetWindowLongPtrW(h, GWL_EXSTYLE); DWORD cloaked = 0;
    if (!(st & WS_VISIBLE) || !(st & WS_THICKFRAME) || (st & (WS_MINIMIZE | WS_MAXIMIZE | WS_CHILD)) || (ex & (WS_EX_TOOLWINDOW | WS_EX_TOPMOST))) return false;
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked); return !cloaked && Vis(h, v) && !IsRectEmpty(v);
}
static bool InSight(const Win& w, int s) {   // some of it can be seen along side s (not buried under other windows)
    for (int k = 1; k <= 3; k++) {
        LONG x = s == L ? w.v.left + 14 : s == R ? w.v.right - 14 : w.v.left + (w.v.right - w.v.left) * k / 4, y = s == T ? w.v.top + 14 : s == B ? w.v.bottom - 14 : w.v.top + (w.v.bottom - w.v.top) * k / 4;
        if (GetAncestor(WindowFromPoint(POINT{x, y}), GA_ROOT) == w.h) return true;
    }
    return false;
}
static std::vector<Win> Windows(HWND like) {   // on the same screen, front to back
    struct Q { std::vector<Win> w; HMONITOR m; } q = {{}, MonitorFromWindow(like, MONITOR_DEFAULTTONEAREST)};
    EnumWindows([](HWND h, LPARAM l) -> BOOL { Q& q = *(Q*)l; RECT v; if (Usable(h, &v) && MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST) == q.m) q.w.push_back({h, v}); return TRUE; }, (LPARAM)&q);
    return q.w;
}
// Pairs seen side by side. Remembered, so that clicking one that was covered brings its partner back too.
static std::vector<std::pair<HWND, HWND>> gLinks;
static bool TouchAny(const RECT& a, const RECT& b, int gap, int* side = nullptr) { for (int s = 0; s < 4; s++) if (Touch(a, b, s, gap)) { if (side) *side = s; return true; } return false; }
static bool Linked(HWND a, HWND b) { for (auto& l : gLinks) if ((l.first == a && l.second == b) || (l.first == b && l.second == a)) return true; return false; }
// b now lies against side s of a: whoever a was linked with there and b has covered isn't its neighbour any more.
static void Outdated(const Win& a, const Win& b, int s, int gap) {
    for (size_t i = 0; i < gLinks.size();) { auto& l = gLinks[i]; Win x = {l.first == a.h ? l.second : l.second == a.h ? l.first : nullptr, {}}; RECT u; if (x.h && Vis(x.h, &x.v) && Touch(a.v, x.v, s, gap) && IntersectRect(&u, &x.v, &b.v) && !InSight(x, s ^ 2)) gLinks.erase(gLinks.begin() + i); else i++; }
}
static void Learn(HWND like) {
    int g = Gap(); for (size_t i = 0; i < gLinks.size();) { RECT a, b; if (!Vis(gLinks[i].first, &a) || !Vis(gLinks[i].second, &b) || (!IsIconic(gLinks[i].first) && !IsIconic(gLinks[i].second) && !IsZoomed(gLinks[i].first) && !IsZoomed(gLinks[i].second) && !TouchAny(a, b, g))) gLinks.erase(gLinks.begin() + i); else i++; }
    auto w = Windows(like); int s;
    for (size_t i = 0; i < w.size(); i++) for (size_t j = i + 1; j < w.size(); j++) if (TouchAny(w[i].v, w[j].v, g, &s) && !Linked(w[i].h, w[j].h) && InSight(w[i], s) && InSight(w[j], s ^ 2)) { Outdated(w[i], w[j], s, g); Outdated(w[j], w[i], s ^ 2, g); gLinks.push_back({w[i].h, w[j].h}); }
}
static std::vector<Win> Group(HWND h) {   // h first, then every window it touches, directly or through others
    std::vector<Win> g; RECT v; if (!Usable(h, &v)) return g; g.push_back({h, v}); int gap = Gap(); auto w = Windows(h);
    for (size_t i = 0; i < g.size(); i++) for (auto& o : w) if (Linked(g[i].h, o.h) && TouchAny(g[i].v, o.v, gap)) { bool in = false; for (auto& k : g) in |= k.h == o.h; if (!in) g.push_back(o); }
    return g;
}
// The windows along the line that side s of g[0] is on: those against it, those against them, ... -> which of their sides lies on it.
static std::vector<std::pair<int, int>> Line(const std::vector<Win>& g, int s, int gap) {
    std::vector<std::pair<int, int>> r = {{0, s}};
    for (size_t i = 0; i < r.size(); i++) for (int k = 0; k < (int)g.size(); k++) { bool in = false; for (auto& q : r) in |= q.first == k; if (!in && Touch(g[r[i].first].v, g[k].v, r[i].second, gap)) r.push_back({k, r[i].second ^ 2}); }
    r.erase(r.begin()); return r;
}
static RECT Pulled(RECT v, int side, LONG line, int s, int gap) {   // `side` of v brought to the dragged line (s: the side being dragged), leaving a little of the window
    LONG to = side == s ? line : line + (s >= R ? gap : -gap), far_ = Side(v, side ^ 2), least = side & 1 ? 120 : 200; Side(v, side) = side >= R ? std::max(to, far_ + least) : std::min(to, far_ - least); return v;
}

// The two sides of that line change windows: each takes the other's place, the places stay as they are. least: the smallest each window can be
// across the line; one that doesn't fit moves the line just enough. (ponytail: a side that isn't one block can end up over the windows beside it.)
static std::vector<RECT> Swapped(const std::vector<Win>& g, int s, int gap, const std::vector<LONG>& least) {   // s: R or B
    std::vector<RECT> to; for (auto& w : g) to.push_back(w.v); RECT a = g[0].v, b{}; auto line = Line(g, s, gap); line.insert(line.begin(), {0, s}); LONG na = 0, nb = 0;   // na, nb: what the windows coming to a, to b need
    for (auto& f : line) { bool first = f.second == s; RECT& u = first ? a : b; UnionRect(&u, &u, &g[f.first].v); LONG& n = first ? nb : na; if (!least.empty()) n = std::max(n, least[f.first]); }
    if (IsRectEmpty(&b)) return to; LONG wa = Side(a, s) - Side(a, s ^ 2), wb = Side(b, s) - Side(b, s ^ 2), d = na + nb > wa + wb ? 0 : na > wa ? na - wa : nb > wb ? wb - nb : 0;   // (no room for both: stays)
    RECT a2 = a, b2 = b; Side(a2, s) += d; Side(b2, s ^ 2) += d;
    for (auto& f : line) { const RECT &from = f.second == s ? a : b, &in = f.second == s ? b2 : a2; RECT& t = to[f.first];
        auto x = [&](LONG v) { return in.left + MulDiv(v - from.left, in.right - in.left, from.right - from.left); }; auto y = [&](LONG v) { return in.top + MulDiv(v - from.top, in.bottom - in.top, from.bottom - from.top); }; t = {x(t.left), y(t.top), x(t.right), y(t.bottom)}; }
    return to;
}

static void SetZone(HWND h, int zone, RECT at);
// ---- dragging the border between windows, either by the bar below (bar), or by a window's own edge (h: the window Windows is resizing)
struct Panel { int i; HBITMAP icon; };   // i: which window of the group
static struct { HWND h = nullptr; bool bar = false; int side = 0, grab = 0; LONG lo = 0, hi = 0; std::vector<Win> g; std::vector<RECT> to; std::vector<Panel> in; } gDrag;   // to: where each will be; in: the ones that change
static bool Light() { DWORD v = 0, n = 4; RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &n); return v != 0; }

// The cover: the panels, one window over the whole group and cut to the ones that change, so they can't come apart.
static HWND gCover; static RECT gCoverAt; static HRGN gCoverRgn = nullptr; static int gCoverAlpha = 0; static bool gCoverOn = false; static ULONGLONG gLand = 0, gThere = 0;   // gLand: when the border was let go; gThere: when the windows had their new size
// Swapping: live pictures of the windows, moved by the compositor, slide over the cover; the windows themselves change places under it. A picture
// is never stretched: a window that grows does so at the start and is uncovered bit by bit, one that shrinks is covered up and does so at the end.
static struct { bool on = false, last = false; double start = 0, there = 0; std::vector<HTHUMBNAIL> pic; } gSlide;   // last: the ones that get smaller have been told to; there: when all had their place
static double NowF() { LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return c.QuadPart * 1000.0 / f.QuadPart; }   // ms
static HBITMAP IconOf(HWND h) {   // the app's icon, 64 px, by its id (Store apps share one exe) or its exe
    std::wstring id, exe; wchar_t b[1024]; DWORD pid = 0, n = 1024; GetWindowThreadProcessId(h, &pid);
    typedef HRESULT(WINAPI * GPS)(HWND, REFIID, void**); static GPS gps = (GPS)(void*)GetProcAddress(GetModuleHandleW(L"shell32.dll"), "SHGetPropertyStoreForWindow"); static const PROPERTYKEY app = {{0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};
    IPropertyStore* ps = nullptr; if (gps && SUCCEEDED(gps(h, IID_IPropertyStore, (void**)&ps))) { PROPVARIANT v; PropVariantInit(&v); if (SUCCEEDED(ps->GetValue(app, &v)) && v.vt == VT_LPWSTR && v.pwszVal) id = std::wstring(L"shell:AppsFolder\\") + v.pwszVal; PropVariantClear(&v); ps->Release(); }
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) { if (QueryFullProcessImageNameW(p, 0, b, &n)) exe = b; CloseHandle(p); }
    HBITMAP bm = nullptr; int z = MulDiv(64, (int)GetDpiForWindow(gCover), 96);
    for (auto& from : {id, exe}) { IShellItemImageFactory* fac = nullptr; if (!bm && !from.empty() && SUCCEEDED(SHCreateItemFromParsingName(from.c_str(), nullptr, IID_IShellItemImageFactory, (void**)&fac))) { if (FAILED(fac->GetImage(SIZE{z, z}, SIIGBF_ICONONLY, &bm))) bm = nullptr; fac->Release(); } }
    return bm;
}
static void CoverPaint(HDC to) {
    static HDC dc = nullptr, ic = nullptr; static HBITMAP bm = nullptr; static SIZE sz{}; int w = gCoverAt.right - gCoverAt.left, h = gCoverAt.bottom - gCoverAt.top;
    if (!dc) { dc = CreateCompatibleDC(nullptr); ic = CreateCompatibleDC(nullptr); }
    if (!bm || sz.cx != w || sz.cy != h) { HBITMAP b = CreateCompatibleBitmap(to, w, h); if (!b) return; SelectObject(dc, b); if (bm) DeleteObject(bm); bm = b; sz = {w, h}; }
    bool light = Light(); int edge = MulDiv(3, (int)GetDpiForWindow(gCover), 96); auto fill = [&](const RECT& r, int c) { SetDCBrushColor(dc, RGB(c, c, c)); FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH)); };
    fill({0, 0, w, h}, light ? 225 : 28);
    if (!gSlide.on) for (size_t k = gDrag.in.size(); k--;) {   // (the dragged window, the first, on top)
        const Panel& p = gDrag.in[k]; RECT q = gDrag.to[p.i]; OffsetRect(&q, -gCoverAt.left, -gCoverAt.top); InflateRect(&q, -edge, -edge); fill(q, light ? 246 : 44);
        BITMAP b; if (!p.icon || !GetObjectW(p.icon, sizeof b, &b)) continue; HGDIOBJ old = SelectObject(ic, p.icon); int bh = std::abs(b.bmHeight);
        GdiAlphaBlend(dc, (q.left + q.right - b.bmWidth) / 2, (q.top + q.bottom - bh) / 2, b.bmWidth, bh, ic, 0, 0, b.bmWidth, bh, BLENDFUNCTION{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA}); SelectObject(ic, old);
    }
    BitBlt(to, 0, 0, w, h, dc, 0, 0, SRCCOPY);
}
static LRESULT CALLBACK CoverProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); CoverPaint(dc); EndPaint(h, &ps); return 0; }
    return m == WM_ERASEBKGND ? 1 : DefWindowProcW(h, m, w, l);
}
static void CoverHide() { for (auto t : gSlide.pic) DwmUnregisterThumbnail(t); gSlide.pic.clear(); gSlide.on = false; gLand = gThere = 0; if (!gCoverOn) return; gCoverOn = false; KillTimer(gCtl, 3); ShowWindow(gCover, SW_HIDE); }
static void CoverShow() {
    if (!gCoverOn) {
        RECT u{}; for (auto& w : gDrag.g) UnionRect(&u, &u, &w.v); gCoverAt = u; gCoverAlpha = 0; SetLayeredWindowAttributes(gCover, 0, 0, LWA_ALPHA);
        HWND q = GetTopWindow(nullptr); for (; q; q = GetWindow(q, GW_HWNDNEXT)) { bool in = false; for (auto& w : gDrag.g) in |= w.h == q; if (in) break; } HWND after = q ? GetWindow(q, GW_HWNDPREV) : nullptr; if (after == gCover) after = GetWindow(gCover, GW_HWNDPREV);   // right in front of the group
        SetWindowPos(gCover, after ? after : HWND_TOP, u.left, u.top, u.right - u.left, u.bottom - u.top, SWP_NOACTIVATE | SWP_SHOWWINDOW); gCoverOn = true; SetTimer(gCtl, 3, 10, nullptr);
    }
    HRGN all = CreateRectRgn(0, 0, 0, 0);
    for (auto& p : gDrag.in) {
        RECT r; const RECT &v = gDrag.g[p.i].v, &t = gDrag.to[p.i]; UnionRect(&r, &v, &t);
        HRGN one = CreateRectRgn(r.left - gCoverAt.left, r.top - gCoverAt.top, r.right - gCoverAt.left, r.bottom - gCoverAt.top); CombineRgn(all, all, one, RGN_OR); DeleteObject(one);
    }
    if (!gCoverRgn || !EqualRgn(all, gCoverRgn)) { if (!gCoverRgn) gCoverRgn = CreateRectRgn(0, 0, 0, 0); CombineRgn(gCoverRgn, all, nullptr, RGN_COPY); SetWindowRgn(gCover, all, FALSE); } else DeleteObject(all);
    InvalidateRect(gCover, nullptr, FALSE); UpdateWindow(gCover);
}
static std::map<HWND, HBITMAP> gIcons;
static void Join(int i) {
    for (auto& p : gDrag.in) if (p.i == i) return;
    HWND h = gDrag.g[i].h; auto f = gIcons.find(h); gDrag.in.push_back({i, f == gIcons.end() ? nullptr : f->second}); if (f != gIcons.end()) return;
    for (auto q = gIcons.begin(); q != gIcons.end();) if (IsWindow(q->first)) ++q; else { if (q->second) DeleteObject(q->second); q = gIcons.erase(q); }
    gIcons[h] = nullptr; CloseHandle(CreateThread(nullptr, 0, [](LPVOID w) -> DWORD { static SRWLOCK one = SRWLOCK_INIT; AcquireSRWLockExclusive(&one); CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); HBITMAP b = IconOf((HWND)w); CoUninitialize(); ReleaseSRWLockExclusive(&one); PostMessageW(gCtl, WM_APP + 2, (WPARAM)w, (LPARAM)b); return 0; }, h, 0, nullptr));   // (the first one can take 0.2 s; one after the other: asked for the same icon twice at once, Windows gives it only once)
}
static void IconHere(HWND h, HBITMAP b) { if (b) gIcons[h] = b; else gIcons.erase(h); for (auto& p : gDrag.in) if (gDrag.g[p.i].h == h) p.icon = b; if (gCoverOn) InvalidateRect(gCover, nullptr, FALSE); }
static void Land() {   // let go: the windows take their new size under the cover
    if (!gCoverOn) return;
    for (auto& p : gDrag.in) if (gDrag.g[p.i].h != gDrag.h && !EqualRect(&gDrag.to[p.i], &gDrag.g[p.i].v)) SetVisible(gDrag.g[p.i].h, gDrag.to[p.i]);
    gLand = GetTickCount64(); gThere = 0;
}
static void CoverTick() {   // fades in; after letting go, out again once the windows are there and had a moment to draw themselves
    if (!gLand) { if (gCoverAlpha < 255) SetLayeredWindowAttributes(gCover, 0, (BYTE)(gCoverAlpha = std::min(255, gCoverAlpha + 64)), LWA_ALPHA); return; }
    ULONGLONG now = GetTickCount64();
    if (!gThere) { bool all = true; for (auto& p : gDrag.in) { RECT v; if (Vis(gDrag.g[p.i].h, &v)) for (int s = 0; s < 4; s++) all &= Near(Side(v, s), Side(gDrag.to[p.i], s), 2); } if (all || now - gLand > 700) { gThere = now; Learn(gDrag.g[0].h); } return; }   // (700 ms: one that hangs, or won't be that size)
    if (now - gThere < 100) return;
    if ((gCoverAlpha -= 40) > 0) SetLayeredWindowAttributes(gCover, 0, (BYTE)gCoverAlpha, LWA_ALPHA); else CoverHide();
}

static void Pictures(double k) {   // k: how far, 0..1
    auto mix = [k](LONG a, LONG b) { return (LONG)std::lround(a + (b - a) * k); };
    for (size_t i = 0; i < gSlide.pic.size(); i++) {
        const int w = gDrag.in[i].i; const RECT &a = gDrag.g[w].v, &b = gDrag.to[w]; SIZE full; if (FAILED(DwmQueryThumbnailSourceSize(gSlide.pic[i], &full))) continue;
        const LONG x = mix(a.left, b.left) - gCoverAt.left, y = mix(a.top, b.top) - gCoverAt.top, cx = std::min(full.cx, mix(a.right - a.left, b.right - b.left)), cy = std::min(full.cy, mix(a.bottom - a.top, b.bottom - b.top));
        DWM_THUMBNAIL_PROPERTIES p{}; p.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_VISIBLE; p.fVisible = TRUE; p.rcSource = {0, 0, cx, cy}; p.rcDestination = {x, y, x + cx, y + cy}; DwmUpdateThumbnailProperties(gSlide.pic[i], &p);
    }
}
static bool Shrinks(int i) { const RECT &a = gDrag.g[i].v, &b = gDrag.to[i]; return b.right - b.left < a.right - a.left || b.bottom - b.top < a.bottom - a.top; }
static bool SlideStart() {   // gDrag.g -> gDrag.to; false: no pictures to be had, just move them
    gSlide.on = true; gSlide.last = false; gSlide.there = 0; CoverShow(); for (auto& p : gDrag.in) { HTHUMBNAIL t; if (FAILED(DwmRegisterThumbnail(gCover, gDrag.g[p.i].h, &t))) { CoverHide(); return false; } gSlide.pic.push_back(t); }
    Pictures(0); DwmFlush(); gCoverAlpha = 255; SetLayeredWindowAttributes(gCover, 0, 255, LWA_ALPHA); DwmFlush();   // the pictures lie where the windows are: nothing changes to the eye
    for (auto& p : gDrag.in) if (!Shrinks(p.i)) SetVisible(gDrag.g[p.i].h, gDrag.to[p.i]);
    gSlide.start = NowF(); return true;
}
static void SlideStep() {
    double now = NowF(), t = (now - gSlide.start) / 280; Pictures(t >= 1 ? 1 : t * t * (3 - 2 * t)); if (t < 1) return;
    if (!gSlide.last) { gSlide.last = true; for (auto& p : gDrag.in) if (Shrinks(p.i)) SetVisible(gDrag.g[p.i].h, gDrag.to[p.i]); return; }
    if (!gSlide.there) { bool all = true; for (auto& p : gDrag.in) { RECT v; if (Vis(gDrag.g[p.i].h, &v)) for (int s = 0; s < 4; s++) all &= Near(Side(v, s), Side(gDrag.to[p.i], s), 2); } if (all || t > 3.5) gSlide.there = now; return; }
    if (now - gSlide.there > 100) { HWND h = gDrag.g[0].h; CoverHide(); Learn(h); }   // (a moment to draw themselves)
}

// The bar: shown while the mouse is on the border between two windows of a group, and while that border is dragged.
static HWND gBar; static RECT gBarAt; static bool gBarOn = false; static int gBarSide = R; static BYTE gBarAlpha = 0; static HWND gBarOf = nullptr;
static int Px(int n) { return MulDiv(n, (int)GetDpiForWindow(gBar), 96); }
static bool gOnSwap = false, gAtGrip = false, gSwapOut = false; static double gSwapA = 0;   // the mouse is on the swap button; at the grip; has been for a second, so the button is out; how far it has faded in
static bool gPress = false;   // the button is held down: let go without moving it swaps, else it is a drag like any other
static const int kSwapR = 13;   // the button, in the middle of the grip: its radius
static bool HasSwap() { LONG w = gBarAt.right - gBarAt.left, h = gBarAt.bottom - gBarAt.top; return !(gDrag.bar && gCoverOn) && !gDrag.h && std::max(w, h) >= 4 * Px(kSwapR); }
static bool OnBar(POINT p, double* a, double* b) { *a = p.x + .5 - (gBarAt.left + gBarAt.right) / 2.0; *b = p.y + .5 - (gBarAt.top + gBarAt.bottom) / 2.0; if (gBarSide != R) std::swap(*a, *b); return PtInRect(&gBarAt, p); }   // a: across the bar, b: along it, from its middle
static bool OnSwap(POINT p) { double a, b; OnBar(p, &a, &b); return gSwapOut && HasSwap() && std::hypot(a, b) <= Px(kSwapR); }
static bool AtGrip(POINT p) { double a, b; return OnBar(p, &a, &b) && std::fabs(b) <= Px(30); }
static void BarPaint() {   // a plain strip with a grip in the middle and the swap button, in Windows' light or dark colours
    int w = gBarAt.right - gBarAt.left, h = gBarAt.bottom - gBarAt.top; if (w < 1 || h < 1) return; const bool light = Light(), up = w < h, swap = gSwapA > 0 && HasSwap();
    BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32}; DWORD* px = nullptr; HDC dc = CreateCompatibleDC(nullptr); HBITMAP bm = CreateDIBSection(dc, &bi, 0, (void**)&px, nullptr, 0); if (!bm) { DeleteDC(dc); return; }
    const double one = Px(100) / 100.0, back = light ? 243 : 32, grip = light ? 96 : gDrag.bar && gCoverOn ? 255 : 178, knob = light ? (gOnSwap ? 214 : 232) : (gOnSwap ? 84 : 58), sign = light ? 40 : 240, rad = 2 * one, len = (gDrag.bar && gCoverOn ? 30 : 22) * one, half = Px(12) / 2.0;
    static const double seg[6][4] = {{-5.5, -3, 5.5, -3}, {2.5, -6, 5.5, -3}, {2.5, 0, 5.5, -3}, {-5.5, 3, 5.5, 3}, {-2.5, 0, -5.5, 3}, {-2.5, 6, -5.5, 3}};   // two arrows, one each way across the border
    auto in = [](double d) { return std::min(1.0, std::max(0.0, d + .5)); };   // how much of the pixel is inside a shape whose edge is d away
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        double a = up ? x + .5 - w / 2.0 : y + .5 - h / 2.0, b = up ? y + .5 - h / 2.0 : x + .5 - w / 2.0, cover = in(half - std::fabs(a)), c = back;   // a: across the bar, b: along it
        c += (grip - c) * in(rad - std::hypot(a, std::max(0.0, std::fabs(b) - (len - rad))));
        if (const double v = b; swap && std::fabs(v) < (kSwapR + 1) * one) {
            double k = in(kSwapR * one - std::hypot(a, v)) * gSwapA, d = 1e9; for (auto& q : seg) { double ax = q[0] * one, ay = q[1] * one, dx = q[2] * one - ax, dy = q[3] * one - ay, t = std::min(1.0, std::max(0.0, ((a - ax) * dx + (v - ay) * dy) / (dx * dx + dy * dy))); d = std::min(d, std::hypot(a - ax - t * dx, v - ay - t * dy)); }
            c += (knob - c) * k; c += (sign - c) * in(.75 * one - d) * gSwapA; cover = std::max(cover, k);
        }
        DWORD v = (DWORD)std::lround(c * cover); px[y * w + x] = (DWORD)std::lround(255 * cover) << 24 | v << 16 | v << 8 | v;
    }
    HGDIOBJ old = SelectObject(dc, bm); POINT at = {gBarAt.left, gBarAt.top}, z = {0, 0}; SIZE sz = {w, h}; BLENDFUNCTION bf = {AC_SRC_OVER, 0, gBarAlpha, AC_SRC_ALPHA}; UpdateLayeredWindow(gBar, nullptr, &at, &sz, dc, &z, 0, &bf, ULW_ALPHA); SelectObject(dc, old); DeleteObject(bm); DeleteDC(dc);
}
static RECT BarRect(const std::vector<Win>& g, int s, int gap, LONG line) {   // along everything on the line that side s of g[0] is on, centred on the border
    RECT u = g[0].v; bool up = !(s & 1); for (auto& f : Line(g, s, gap)) { const RECT& v = g[f.first].v; if (up) { u.top = std::min(u.top, v.top); u.bottom = std::max(u.bottom, v.bottom); } else { u.left = std::min(u.left, v.left); u.right = std::max(u.right, v.right); } }
    LONG c = line + (s >= R ? gap : -gap) / 2, w = Px(28);   // (the strip is 12; the rest, see-through and open to clicks, is for the swap button)
    if (up) { u.left = c - w / 2; u.right = u.left + w; } else { u.top = c - w / 2; u.bottom = u.top + w; } return u;
}
static void BarHide() { if (!gBarOn) return; gBarOn = gOnSwap = gAtGrip = gSwapOut = false; gSwapA = 0; gBarAlpha = 0; KillTimer(gCtl, 4); KillTimer(gCtl, 5); ShowWindow(gBar, SW_HIDE); }
static void BarShow(const RECT& at, int s) {
    bool same = gBarOn && gBarSide == s && at.right - at.left == gBarAt.right - gBarAt.left && at.bottom - at.top == gBarAt.bottom - gBarAt.top; gBarAt = at; gBarSide = s;
    if (same) SetWindowPos(gBar, nullptr, at.left, at.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); else BarPaint();
    if (!gBarOn) { gBarOn = true; SetWindowPos(gBar, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW); }
}
static void Hover(POINT p) {   // the mouse moved on the bar
    if (bool at = AtGrip(p); at != gAtGrip) { gAtGrip = at; if (at) SetTimer(gCtl, 5, 1000, nullptr); else { KillTimer(gCtl, 5); gSwapOut = false; SetTimer(gCtl, 4, 10, nullptr); } }
    if (bool on = OnSwap(p); on != gOnSwap) { gOnSwap = on; BarPaint(); }
}
static void SwapOut() { KillTimer(gCtl, 5); if (!gAtGrip || gDrag.bar) return; gSwapOut = true; SetTimer(gCtl, 4, 10, nullptr); POINT p; GetCursorPos(&p); Hover(p); }   // a second at the grip
static void SwapFade() { gSwapA = std::min(1.0, std::max(0.0, gSwapA + (gSwapOut ? .2 : -.2))); if (gSwapA <= 0 || gSwapA >= 1) KillTimer(gCtl, 4); if (gBarOn) BarPaint(); }
// Is p on a border between two windows of a group? Then the group, the left or upper one of the two first.
static bool Border(POINT p, std::vector<Win>* g, int* side) {
    HWND under = GetAncestor(WindowFromPoint(p), GA_ROOT); int gap = Gap(), reach = Px(4) + gap / 2; bool own = under == gBar;
    for (auto& l : gLinks) {
        RECT a, b; if (!own && under != l.first && under != l.second && gap == 0) continue; if (!Usable(l.first, &a) || !Usable(l.second, &b)) continue;
        int s; if (!TouchAny(a, b, gap, &s)) continue; HWND h = l.first; if (s < R) { std::swap(a, b); s ^= 2; h = l.second; }   // now b is right of or below a
        LONG line = (Side(a, s) + gap / 2 + Side(b, s ^ 2) - gap / 2) / 2, x = s == R ? p.x : p.y, y = s == R ? p.y : p.x, y1 = std::max(s == R ? a.top : a.left, s == R ? b.top : b.left), y2 = std::min(s == R ? a.bottom : a.right, s == R ? b.bottom : b.right);
        if (std::abs((int)(x - line)) > (own ? Px(15) : reach) || y < y1 || y >= y2) continue;
        if (!own && (!InSight({h, a}, s) || !InSight({h == l.first ? l.second : l.first, b}, s ^ 2))) continue;   // (one of them may be behind another window)
        *g = Group(h); *side = s; return g->size() > 1;
    }
    return false;
}
static void BarPoll() {   // where the mouse is, 25 times a second
    static POINT was; static int still = 0; POINT p; GetCursorPos(&p);
    if (gDrag.bar || gDrag.h || gLand || gSlide.on) return;
    if (gBarOn && gBarAlpha < 240) { gBarAlpha = (BYTE)std::min(240, gBarAlpha + 80); BarPaint(); }
    if (gBarOn) { Hover(p); if (gSwapOut) { was = p; return; } }   // (the corners beside the button are see-through: not gone from the bar yet)
    if (p.x == was.x && p.y == was.y && (gBarOn || still != 1)) return;
    was = p; std::vector<Win> g; int s; bool on = (gBarOn || !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) && Border(p, &g, &s);
    if (!on && !gBarOn && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {   // at the edge of a window that isn't known to have a neighbour: look
        HWND h = GetAncestor(WindowFromPoint(p), GA_ROOT); RECT v; if (Usable(h, &v) && (std::abs((int)(p.x - v.left)) < 10 || std::abs((int)(p.x - v.right)) < 10 || std::abs((int)(p.y - v.top)) < 10 || std::abs((int)(p.y - v.bottom)) < 10)) { Learn(h); on = Border(p, &g, &s); }
    }
    if (!on) { still = 0; BarHide(); return; }
    if (!gBarOn && ++still < 2) return;   // only passing over
    gBarOf = g[0].h; LONG line = Side(g[0].v, s); for (auto& f : Line(g, s, Gap())) if (f.second != s) { line = (line + Side(g[f.first].v, f.second) - Gap()) / 2; break; }
    if (!gBarOn) gBarAlpha = 80;
    BarShow(BarRect(g, s, Gap(), line), s);
}
static SIZE Least(HWND h) {   // the smallest it lets itself be made
    MINMAXINFO m{}; m.ptMinTrackSize = {GetSystemMetrics(SM_CXMINTRACK), GetSystemMetrics(SM_CYMINTRACK)}; DWORD_PTR r; SendMessageTimeoutW(h, WM_GETMINMAXINFO, 0, (LPARAM)&m, SMTO_ABORTIFHUNG, 100, &r);
    return {std::max(200L, m.ptMinTrackSize.x), std::max(120L, m.ptMinTrackSize.y)};
}
static void BarDown(POINT p) {
    CoverHide(); gDrag.g = Group(gBarOf); gDrag.in.clear(); if (gDrag.g.size() < 2) { BarHide(); return; }
    int s = gDrag.side = gBarSide, gap = Gap(); gDrag.lo = s == R ? gDrag.g[0].v.left : gDrag.g[0].v.top; gDrag.hi = 1 << 30; LONG line = Side(gDrag.g[0].v, s); gDrag.grab = (s == R ? p.x : p.y) - line; gDrag.lo += s == R ? Least(gBarOf).cx : Least(gBarOf).cy; Join(0);
    for (auto& f : Line(gDrag.g, s, gap)) { const Win& w = gDrag.g[f.first]; SIZE m = Least(w.h); LONG k = s == R ? m.cx : m.cy; if (f.second == s) gDrag.lo = std::max(gDrag.lo, Side(w.v, s ^ 2) + k); else gDrag.hi = std::min(gDrag.hi, Side(w.v, s) - k - gap); Join(f.first); }
    if (gDrag.lo >= gDrag.hi) return;
    gDrag.bar = true; SetCapture(gBar); BarPaint();
}
static void BarMove(POINT p) {
    if (!gDrag.bar) return; int s = gDrag.side, gap = Gap(); LONG line = std::min(gDrag.hi, std::max(gDrag.lo, (LONG)(s == R ? p.x : p.y) - gDrag.grab));
    const bool first = !gCoverOn; if (first && gPress && std::abs((int)(line - Side(gDrag.g[0].v, s))) < Px(5)) return;   // (a click is never quite still)
    if (line == (gCoverOn ? Side(gDrag.to[0], s) : Side(gDrag.g[0].v, s))) return;
    gDrag.to.clear(); for (auto& w : gDrag.g) gDrag.to.push_back(w.v); Side(gDrag.to[0], s) = line; for (auto& f : Line(gDrag.g, s, gap)) gDrag.to[f.first] = Pulled(gDrag.to[f.first], f.second, line, s, gap);
    CoverShow(); BarShow(BarRect(gDrag.g, s, gap, line), s); if (first) BarPaint(); DwmFlush();   // (one step for each frame of the screen, whatever the mouse sends)
}
static void Swap();
static void BarUp(bool let) { if (!gDrag.bar) return; POINT p; GetCursorPos(&p); BarMove(p); gDrag.bar = false; ReleaseCapture(); const bool click = let && gPress && !gCoverOn; gPress = false; if (click) Swap(); else { BarPaint(); Land(); } }   // let: the button was let go (not: another window took the mouse)
static void Swap() {
    CoverHide(); gDrag.g = Group(gBarOf); gDrag.in.clear(); if (gDrag.g.size() < 2) return; std::vector<LONG> least; for (auto& w : gDrag.g) { SIZE m = Least(w.h); least.push_back(gBarSide == R ? m.cx : m.cy); } gDrag.to = Swapped(gDrag.g, gBarSide, Gap(), least); BarHide();
    for (int i = 0; i < (int)gDrag.g.size(); i++) if (!EqualRect(&gDrag.to[i], &gDrag.g[i].v)) { gDrag.in.push_back({i, nullptr}); SetZone(gDrag.g[i].h, -1, {}); }
    if (!gDrag.in.empty() && !SlideStart()) for (auto& p : gDrag.in) SetVisible(gDrag.g[p.i].h, gDrag.to[p.i]);
}
static LRESULT CALLBACK BarProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    POINT p; switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_SETCURSOR: GetCursorPos(&p); SetCursor(LoadCursorW(nullptr, OnSwap(p) ? IDC_HAND : gBarSide == R ? IDC_SIZEWE : IDC_SIZENS)); return TRUE;
    case WM_LBUTTONDOWN: GetCursorPos(&p); gPress = OnSwap(p); BarDown(p); if (gPress && !gDrag.bar) { gPress = false; Swap(); } return 0;   // (no room to drag: it can still swap)
    case WM_MOUSEMOVE: GetCursorPos(&p); if (gDrag.bar) BarMove(p); else Hover(p); return 0;
    case WM_LBUTTONUP: BarUp(true); return 0;
    case WM_CAPTURECHANGED: BarUp(false); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// Picked up, not resized? A resize leaves the side across from the dragged one where it is. (The size alone doesn't tell: a snapped window
// gets its old size back as soon as it is picked up.)
static bool PickedUp(const RECT& o, const RECT& n) { return (!Near(o.left, n.left, 2) && !Near(o.right, n.right, 2)) || (!Near(o.top, n.top, 2) && !Near(o.bottom, n.bottom, 2)); }
static void DragStart(HWND h) { CoverHide(); BarHide(); Learn(h); gDrag.g = Group(h); gDrag.in.clear(); gDrag.h = gDrag.g.size() > 1 ? h : nullptr; if (gDrag.h) PostMessageW(gCtl, WM_NULL, 0, 0); }   // (wakes the loop at the end of this file, which takes the steps)
static void DragStep() {
    static RECT was; RECT n; if (!gDrag.h || !Vis(gDrag.h, &n) || (EqualRect(&n, &was) && gCoverOn)) return; was = n; const RECT o = gDrag.g[0].v; int gap = Gap(); if (PickedUp(o, n)) { gDrag.h = nullptr; CoverHide(); BarHide(); return; }   // nothing more to do with this drag
    gDrag.to.clear(); for (auto& w : gDrag.g) gDrag.to.push_back(w.v);
    for (int s = 0; s < 4; s++) if (!Near(Side(n, s), Side(o, s), 2)) {
        auto line = Line(gDrag.g, s, gap); if (!line.empty()) Join(0); for (auto& f : line) { gDrag.to[f.first] = Pulled(gDrag.to[f.first], f.second, Side(n, s), s, gap); Join(f.first); }
        if (!line.empty()) { gBarAlpha = 240; BarShow(BarRect(gDrag.g, s, gap, Side(n, s)), s | 2); }
    }
    if (!gDrag.in.empty()) { gDrag.to[0] = n; CoverShow(); }
}
static void DragEnd() {
    if (gDrag.h) DragStep();
    if (gDrag.h) { BarHide(); Land(); }
    gDrag.h = nullptr;
}

// ---- zones
struct In { HWND h; int zone; RECT at; }; static std::vector<In> gIn;   // which zone a window was put in (its edges may have been dragged since)
static void SetZone(HWND h, int zone, RECT at) { for (size_t i = 0; i < gIn.size();) { if (gIn[i].h == h || !IsWindow(gIn[i].h)) gIn.erase(gIn.begin() + i); else i++; } if (zone >= 0) gIn.push_back({h, zone, at}); }
// A zone next to a window that takes more or less than its own share: only what is left (or all of it). z: every zone, t: the one wanted.
static RECT Fill(RECT t, const RECT& wa, const std::vector<Win>& w, int gap) {
    for (int s = 0; s < 4; s++) {
        LONG edge = Side(t, s), out = Side(wa, s), size = s == L || s == R ? wa.right - wa.left : wa.bottom - wa.top; if (std::abs((int)(edge - out)) <= gap + 10) continue;   // the screen's own edge
        for (auto& o : w) {   // spans the same rows (or columns) and starts at the screen's far side
            bool x = s == L || s == R; if (!Near(x ? o.v.top : o.v.left, x ? t.top : t.left, 10) || !Near(x ? o.v.bottom : o.v.right, x ? t.bottom : t.right, 10) || !Near(Side(o.v, s), out, gap + 10)) continue;
            LONG e = Side(o.v, s ^ 2) + (s >= R ? -gap : gap), part = std::abs((int)(e - out)); if (part * 100 < size * 15 || part * 100 > size * 85) continue;
            Side(t, s) = e; break;
        }
    }
    return t;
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
static HWND Target() {
    HWND h = GetForegroundWindow(); if (!h) return nullptr; h = GetAncestor(h, GA_ROOT);
    wchar_t cls[64] = L""; GetClassNameW(h, cls, 64); if (!wcsncmp(cls, L"Shell_", 6) || !wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"XamlExplorerHostIslandWindow")) return nullptr;   // (the last: Snap Assist, which knows the arrows itself)
    return h;
}
static void Snap(int idx, HWND h = nullptr);
// Halves are what Windows' own Win+Left and Win+Right do. So the key goes to Windows, once TaskbarAutohide has put the windows snapped before
// where Windows can group them with this one. If the window doesn't go there (snapping switched off, a stubborn app), it is placed like in any other zone.
static const ULONG_PTR kMine = 0x5A4F4E45;   // marks the keys sent here
static struct { HWND h; int zone, dir; bool again; } gAsk;
static bool Arranged(HWND h) { typedef BOOL(WINAPI * F)(HWND); static F f = (F)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsWindowArranged"); return f && f(h); }
static bool AskWindows(HWND h, int zone, int dir, const RECT& at) {
    if (Dw(L"Layout", 0) || Gap() || !(GetWindowLongPtrW(h, GWL_STYLE) & WS_THICKFRAME)) return false;
    bool others = false; for (auto& o : Windows(h)) others |= o.h != h && Arranged(o.h);
    HWND t = others ? FindWindowW(L"TaskbarAutohideCtl", nullptr) : nullptr; if (t) PostMessageW(t, WM_APP + 2, (WPARAM)h, 0);
    if (Arranged(h)) ShowWindow(h, SW_RESTORE);   // from the other half: Windows would only let it go
    KillTimer(gCtl, 7); gAsk = {h, zone, dir, false}; SetZone(h, zone, at); SetTimer(gCtl, 6, t ? 80 : 10, nullptr); return true;
}
static void AskNow() {
    KillTimer(gCtl, 6); if (Target() != gAsk.h) { if (IsWindow(gAsk.h)) Snap(gAsk.zone, gAsk.h); return; }   // (somewhere else already)
    bool held = (GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000; INPUT in[4] = {}; int n = 0;
    auto key = [&](WORD vk, bool up) { in[n].type = INPUT_KEYBOARD; in[n].ki.wVk = vk; in[n].ki.dwFlags = KEYEVENTF_EXTENDEDKEY | (up ? KEYEVENTF_KEYUP : 0); in[n++].ki.dwExtraInfo = kMine; }; WORD arrow = gAsk.dir ? VK_RIGHT : VK_LEFT;
    if (!held) key(VK_LWIN, false);
    key(arrow, false); key(arrow, true);
    if (!held) key(VK_LWIN, true);
    SendInput(n, in, sizeof(INPUT)); SetTimer(gCtl, 7, 200, nullptr);
}
static void AskDone() {   // when Win is let go just as the arrow is sent, Windows sees an arrow alone: once more, then
    KillTimer(gCtl, 7); if (!IsWindow(gAsk.h) || Arranged(gAsk.h) || IsIconic(gAsk.h) || IsZoomed(gAsk.h)) { SetTimer(gCtl, (UINT_PTR)gAsk.h, 300, nullptr); return; }
    if (gAsk.again) Snap(gAsk.zone, gAsk.h); else { gAsk.again = true; AskNow(); }
}
static void Arrow(int dir) {
    HWND h = Target(); if (!h) return; auto zr = ZoneRects(h); RECT vb; int cur = -1;
    if (!IsZoomed(h) && !IsIconic(h) && Vis(h, &vb)) { cur = ZoneAt(zr, vb); if (cur < 0) for (auto& q : gIn) if (q.h == h && q.zone < (int)zr.size()) cur = q.zone; }
    if (IsZoomed(h)) { if (dir == 3) ShowWindow(h, SW_RESTORE); else if (dir < 2) { int n = Step(zr, -1, dir); if (n >= 0 && !AskWindows(h, n, dir, zr[n])) Snap(n); } return; }
    int n = Step(zr, cur, dir);
    if (n >= 0) { if (dir > 1 || !AskWindows(h, n, dir, zr[n])) Snap(n); return; }
    if (dir == 2 && (GetWindowLongPtrW(h, GWL_STYLE) & WS_MAXIMIZEBOX)) { SetZone(h, -1, {}); ShowWindow(h, SW_MAXIMIZE); }
    else if (dir == 3) { SetZone(h, -1, {}); ShowWindow(h, SW_MINIMIZE); }
}

static void Snap(int idx, HWND h) {
    if (!h) h = Target();
    if (!h || !(GetWindowLongPtrW(h, GWL_STYLE) & WS_THICKFRAME)) return;   // can't be resized
    auto z = ZoneRects(h); if (idx < 0 || idx >= (int)z.size()) return;
    if (IsZoomed(h) || IsIconic(h)) ShowWindow(h, SW_RESTORE);
    RECT wa, t = z[idx]; if (WorkOf(h, &wa) && Dw(L"Fill", 1)) {
        std::vector<Win> others; for (auto& o : Windows(h)) if (o.h != h) { bool seen = false; for (int s = 0; s < 4 && !seen; s++) seen = InSight(o, s); if (seen) others.push_back(o); }
        t = Fill(t, wa, others, Gap());
    }
    SetVisible(h, t); SetZone(h, idx, t); SetTimer(gCtl, (UINT_PTR)h, 300, nullptr);
}

// ---- hooks
static void CALLBACK WinEvent(HWINEVENTHOOK, DWORD ev, HWND h, LONG idObject, LONG, DWORD, DWORD) {
    if (idObject != OBJID_WINDOW || !h) return;
    if (ev == EVENT_SYSTEM_MOVESIZESTART) DragStart(h);
    else if (ev == EVENT_SYSTEM_MOVESIZEEND) {
        RECT v; bool moved = gDrag.h == h && Vis(h, &v) && v.right - v.left == gDrag.g[0].v.right - gDrag.g[0].v.left && v.bottom - v.top == gDrag.g[0].v.bottom - gDrag.g[0].v.top; if (moved || gDrag.h != h) SetZone(h, -1, {});
        DragEnd(); SetTimer(gCtl, (UINT_PTR)h, 600, nullptr);   // look again once Windows' own snapping has put it down
    } else if (ev == EVENT_SYSTEM_FOREGROUND) {   // the rest of the group comes up right behind it
        if (!gDrag.bar) BarHide(); HWND after = h; auto g = Group(h); for (size_t i = 1; i < g.size(); i++) { SetWindowPos(g[i].h, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS); }
        SetTimer(gCtl, (UINT_PTR)h, 300, nullptr);
    }
}
// Win+Arrows: taken here, so Windows' own snapping never sees them. Pressing Win alone still opens Start, so a key nobody uses
// is slipped in to say "Win was used for something".
static LRESULT CALLBACK KeyLL(int code, WPARAM w, LPARAM l) {
    const KBDLLHOOKSTRUCT* k = (const KBDLLHOOKSTRUCT*)l; static bool eaten[4];
    if (code == HC_ACTION && k->dwExtraInfo != kMine && k->vkCode >= VK_LEFT && k->vkCode <= VK_DOWN) {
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
    if (m == WM_APP + 2) { IconHere((HWND)w, (HBITMAP)l); return 0; }
    if (m == WM_TIMER && w == 2) { BarPoll(); return 0; }
    if (m == WM_TIMER && w == 3) { CoverTick(); return 0; }
    if (m == WM_TIMER && w == 4) { SwapFade(); return 0; }
    if (m == WM_TIMER && w == 5) { SwapOut(); return 0; }
    if (m == WM_TIMER && w == 6) { AskNow(); return 0; }
    if (m == WM_TIMER && w == 7) { AskDone(); return 0; }
    if (m == WM_TIMER) { KillTimer(h, w); if (IsWindow((HWND)w)) Learn((HWND)w); return 0; }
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
    RECT a = {0, 0, 966, 1080}, b = {960, 0, 1920, 1080}; ok("two Terminals 6 px over each other count as touching", Touch(a, b, R, 0) && Touch(b, a, L, 0) && !Touch(a, b, L, 0));
    ok("a gap, a corner and a distant window don't", !Touch(a, {990, 0, 1920, 1080}, R, 0) && !Touch({0, 0, 960, 540}, {960, 500, 1920, 1080}, R, 0)); ok("the chosen gap still counts as touching", Touch({0, 0, 950, 1080}, {970, 0, 1920, 1080}, R, 20));
    std::vector<Win> g = {{nullptr, {960, 0, 1920, 540}}, {nullptr, {0, 0, 960, 1080}}, {nullptr, {960, 540, 1920, 1080}}}; auto l = Line(g, L, 0);
    ok("dragging a corner window's edge takes both others along", l.size() == 2 && l[0] == std::make_pair(1, (int)R) && l[1] == std::make_pair(2, (int)L)); l = Line(g, B, 0); ok("its bottom edge only the one below", l.size() == 1 && l[0] == std::make_pair(2, (int)T));
    r = Pulled(a, R, 700, L, 0); ok("the follower ends where the dragged edge is", r.right == 700 && r.left == 0); r = Pulled(a, R, 700, L, 10); ok("or a gap away", r.right == 690); r = Pulled(a, R, -50, L, 0); ok("but never squeezed to nothing", r.right == 200);
    r = Fill({960, 0, 1920, 1080}, wa, {{nullptr, {0, 0, 700, 1080}}}, 0); ok("a window snapped beside a narrow one gets the rest", r.left == 700 && r.right == 1920); r = Fill({0, 0, 960, 1080}, wa, {{nullptr, {1200, 0, 1920, 1080}}}, 0); ok("on the other side too", r.right == 1200);
    r = Fill({960, 0, 1920, 1080}, wa, {{nullptr, {100, 200, 700, 900}}}, 0); ok("a loose window is ignored", r.left == 960);
    ok("a snapped window picked up (and given its old size back) isn't a resize", PickedUp({960, 0, 1920, 1080}, {1100, 0, 1600, 400}) && PickedUp({0, 0, 960, 1080}, {5, 9, 965, 1089}));
    ok("a dragged edge or corner is", !PickedUp({960, 0, 1920, 1080}, {800, 0, 1920, 1080}) && !PickedUp({960, 0, 1920, 540}, {900, 0, 1920, 600}));
    std::vector<Win> two = {{nullptr, {0, 0, 700, 1080}}, {nullptr, {700, 0, 1920, 1080}}}; auto w = Swapped(two, R, 0, {}); ok("two windows change places, the places stay", w[0].left == 700 && w[0].right == 1920 && w[1].left == 0 && w[1].right == 700);
    w = Swapped(two, R, 0, {200, 800}); ok("one that can't be that small gets what it needs", w[1].right == 800 && w[0].left == 800 && w[0].right == 1920); w = Swapped(two, R, 0, {1000, 1000}); ok("no room for both: the places stay", w[1].right == 700 && w[0].left == 700);
    std::vector<Win> tri = {{nullptr, {0, 0, 600, 1080}}, {nullptr, {610, 0, 1920, 540}}, {nullptr, {610, 540, 1920, 1080}}}; w = Swapped(tri, R, 10, {}); ok("one with the two beside it, the gap kept", w[0].left == 610 && w[0].right == 1920 && w[0].bottom == 1080 && w[1].left == 0 && w[1].right == 600 && w[1].bottom == 540 && w[2].top == 540);
    w = Swapped({{nullptr, {0, 0, 960, 300}}, {nullptr, {0, 300, 960, 1080}}}, B, 0, {}); ok("one above the other too", w[0].top == 300 && w[0].bottom == 1080 && w[1].top == 0 && w[1].bottom == 300);
    fflush(stdout); return bad;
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
    gCtl = w; wc.lpfnWndProc = BarProc; wc.lpszClassName = L"ZonesBar"; RegisterClassW(&wc); gBar = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_LAYERED, L"ZonesBar", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, hi, nullptr);
    wc.lpfnWndProc = CoverProc; wc.lpszClassName = L"ZonesCover"; RegisterClassW(&wc); gCover = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT, L"ZonesCover", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, hi, nullptr);
    Learn(GetForegroundWindow()); SetTimer(w, 2, 40, nullptr);
    SetWindowsHookExW(WH_KEYBOARD_LL, KeyLL, hi, 0);
    SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND, nullptr, WinEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
    SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, WinEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
    for (int i = 1; i <= 9; i++) RegisterHotKey(w, i, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, '0' + i);
    for (MSG m;;) {
        if (!gDrag.h && !gSlide.on) { if (GetMessageW(&m, nullptr, 0, 0) <= 0) return 0; TranslateMessage(&m); DispatchMessageW(&m); continue; }
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) return 0; TranslateMessage(&m); DispatchMessageW(&m); }   // a window's edge is being dragged, or two swap: everything waiting first (the news that it was let go too), then a step for each frame of the screen
        if (gDrag.h) DragStep();
        if (gSlide.on) SlideStep();
        if (FAILED(DwmFlush())) Sleep(8);
    }
}

// DockIt: a small dock for Windows. Drop apps on it to pin them; it shows on every screen.
// One exe, no runtime needed. Works on its own; UtilMax only starts and stops it.
//
//   DockIt.exe                      run (a second copy just makes the running dock show itself)
//   DockIt.exe --quit               close the running dock
//   DockIt.exe --render out.png [W H mouse scale%]   draw one dock into a picture, nothing on screen (to check the look)
//   DockIt.exe --match              list the open app windows and which pin each belongs to
//   DockIt.exe --selftest           checks of the parts with logic in them; exit code 0 = fine
//
// Pins:      %APPDATA%\DockIt\pins.tsv, one per line: name, target, arguments, icon, folder (tab separated, UTF-8)
// Settings:  HKCU\Software\DockIt (numbers, see kCfg). Watched, so a change shows at once, whoever makes it.
//
// How it stays light: everything is drawn by hand into one strip per screen, and only while something moves. A dock
// that isn't moving does nothing; a hidden one gives its picture memory back. Windows tells us about window changes
// (shell hook), with a slow check every 2 s as a backstop.
#include "core.h"

// ---------------------------------------------------------------- the strip each dock is drawn into
static void FreeBits(Dock& d) {
    if (d.dc) { SelectObject(d.dc, d.old); DeleteObject(d.bmp); DeleteDC(d.dc); }
    d.dc = nullptr; d.bmp = nullptr; d.bits = nullptr;
}
static POINT Origin(const Dock& d) {
    return {gCfg.edge == E_RIGHT ? d.area.right - d.W : gCfg.edge == E_LEFT ? d.area.left : d.mon.left,
            gCfg.edge == E_BOTTOM ? d.area.bottom - d.H : gCfg.edge == E_TOP ? d.area.top : d.mon.top};
}
static void Present(Dock& d) {
    if (!d.bits) {
        BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), d.W, -d.H, 1, 32, BI_RGB};
        d.dc = CreateCompatibleDC(nullptr); d.bmp = CreateDIBSection(d.dc, &bi, DIB_RGB_COLORS, (void**)&d.bits, nullptr, 0);
        if (!d.bmp) { DeleteDC(d.dc); d.dc = nullptr; return; }
        d.old = (HBITMAP)SelectObject(d.dc, d.bmp);
    }
    Surf f{d.W, d.H, d.bits}; Paint(d, f, Now());
    POINT o = Origin(d), z{}; SIZE sz{d.W, d.H}; BLENDFUNCTION b{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(d.h, nullptr, &o, &sz, d.dc, &z, 0, &b, ULW_ALPHA); d.dirty = false;
}
// Icon size and strip size for this screen; icons shrink when they'd be longer than the screen edge.
static void Fit(Dock& d) {
    d.slot.assign(gPins.size() + 1, 0); d.gap = gCfg.gap * d.s; d.off = gCfg.offset * d.s; d.base = int(gCfg.icon * d.s);
    int len = d.Horz() ? d.mon.right - d.mon.left : d.mon.bottom - d.mon.top; (d.Horz() ? d.W : d.H) = len;
    float span = gCfg.stretch ? len - 2 * std::round(gCfg.margin * d.s) : len * .95f;   // how long the bar may be
    for (int k = 0; k < 8; k++) {
        d.pad = std::max(5.f, d.base * .40f); float room = span - 2 * d.pad, want = RestLen(d);
        if (want <= room || (d.base <= 16 && d.gap <= 1)) break;
        float q = room / want; d.base = std::max(16, (int)std::floor(d.base * q)); d.gap = std::max(1.f, d.gap * q);
    }
    if (gCfg.stretch) {   // spread the icons out evenly, so the bar reaches from margin to margin
        int ni = 0, ns = 0; for (auto& p : gPins) (p->Sep() ? ns : ni)++;
        if (ni > 1) d.gap = std::max(d.gap, (span - 2 * d.pad - ns * SepWidth(d) - ni * d.base) / (ni - 1));
    }
    d.maxs = gCfg.hover == HV_MAGNIFY ? std::max(d.base, d.base * gCfg.mag / 100) : d.base;
    float up = d.off + Thick(d) + (d.maxs - d.base) + d.base * .6f;
    (d.Horz() ? d.H : d.W) = int(up + (d.Horz() ? 36 : 450) * d.s); d.labelOf.clear(); d.label = Img(); d.dirty = true;
}
static void LoadIcons() {   // makes the sizes the docks need, for the pins that don't have them yet
    std::vector<int> need; for (auto& d : gDocks) { need.push_back(d->base); need.push_back(d->maxs); }
    std::sort(need.begin(), need.end()); need.erase(std::unique(need.begin(), need.end()), need.end());
    auto j = new IconJob; j->sizes = need; j->shadow = gCfg.shadows; j->gen = ++gIconGen;
    for (auto& p : gPins) {
        bool ok = p->Sep(); if (!ok) { ok = !p->pic.empty(); for (int s : need) ok = ok && p->pic.count(s); }
        if (!ok) { j->pins.push_back(p); Pin c; c.target = p->target; c.icon = p->icon; j->what.push_back(c); }
    }
    if (j->pins.empty()) delete j; else CloseHandle(CreateThread(nullptr, 0, IconThread, j, 0, nullptr));
}
static void Refit() {
    for (auto& d : gDocks) { int W = d->W, H = d->H; Fit(*d); if (W != d->W || H != d->H) FreeBits(*d); }
    LoadIcons();
}

// ---------------------------------------------------------------- showing and hiding
static bool gExt;   // something from another program is being dragged over a dock
static RECT BarRect(const Dock& d) {
    float len = RestLen(d), a = RestStart(d, len) - d.pad, b = a + len + 2 * d.pad, x0, y0, x1, y1;
    At(d, a, d.off, x0, y0); At(d, b, d.off + Thick(d), x1, y1); POINT o = Origin(d);
    return {o.x + LONG(std::min(x0, x1)), o.y + LONG(std::min(y0, y1)), o.x + LONG(std::max(x0, x1)), o.y + LONG(std::max(y0, y1))};
}
static RECT EdgeOf(RECT r, int t) {   // the outer t pixels of a screen, on the dock's side
    switch (gCfg.edge) { case E_BOTTOM: r.top = r.bottom - t; break; case E_TOP: r.bottom = r.top + t; break; case E_LEFT: r.right = r.left + t; break; default: r.left = r.right - t; }
    return r;
}
// The strip between the bar and the screen edge. The dock is see-through there, so it doesn't feel a mouse resting in
// it; without this, a dock brought up by pushing the edge would drop, and pop up again, under a mouse left at the edge.
static bool InBand(const Dock& d, POINT p) { RECT r = EdgeOf(d.area, int(d.off + 3 * d.s)); return PtInRect(&r, p) != 0; }
static bool MouseInBand(const Dock& d) { POINT p; GetCursorPos(&p); return InBand(d, p); }
static void Evaluate(Dock& d) {
    bool keep = d.over || d.forced || Now() < d.hold || gDrag >= 0 || gMenu || (d.want && MouseInBand(d));
    bool w = gCfg.hide == H_DODGE ? !d.covered || keep : gCfg.hide == H_AUTO ? keep : true;
    if (d.full && !keep) w = false;
    if (w != d.want) { d.want = w; d.dirty = true; }
    if (d.edge) {
        bool e = !w && !d.full && gCfg.push;
        if (e != !!IsWindowVisible(d.edge)) SetWindowPos(d.edge, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | (e ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    }
}
static void Wake() { if (gCtl) PostMessageW(gCtl, WM_NULL, 0, 0); }   // so the main loop draws what changed
static void DirtyAll() { for (auto& d : gDocks) d->dirty = true; }

// A window that takes the whole work area (some apps fill it without being "maximized").
static bool Fills(const RECT& r, const RECT& work) { return r.left <= work.left + 2 && r.top <= work.top + 2 && r.right >= work.right - 2 && r.bottom >= work.bottom - 2; }
// A window snapped into part of the screen that takes its bottom: it reaches the bottom edge and lines up with another
// edge (halves, thirds, the bottom quarters). A window that only crosses the dock somewhere doesn't count.
static bool Snapped(const RECT& r, const RECT& work) {
    return r.bottom >= work.bottom - 2 && r.bottom <= work.bottom + 2 && (r.top <= work.top + 2 || r.left <= work.left + 2 || r.right >= work.right - 2);
}
static void Scan() {   // which pins have windows, and which docks an app has filled the screen over
    struct S { std::vector<Win> wins; std::vector<RECT> rects; } st;
    EnumWindows([](HWND h, LPARAM l) -> BOOL {
        if (!IsAppWindow(h)) return TRUE;
        S& s = *(S*)l; s.wins.push_back(Describe(h)); RECT r{};
        if (IsIconic(h)) return TRUE;
        if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r))) GetWindowRect(h, &r);
        MONITORINFO mi{sizeof mi}; GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
        if (IsZoomed(h) || Fills(r, mi.rcWork) || Snapped(r, mi.rcWork)) s.rects.push_back(r);   // only those hide the dock
        return TRUE; }, (LPARAM)&st);
    std::vector<std::vector<HWND>> w(gPins.size());
    for (auto& x : st.wins) {
        int best = 0, at = -1;
        for (size_t i = 0; i < gPins.size(); i++) if (!gPins[i]->Sep()) { int m = Match(*gPins[i], x); if (m > best) { best = m; at = (int)i; } }
        if (at >= 0) w[at].push_back(x.h);
    }
    for (size_t i = 0; i < gPins.size(); i++) {
        if (gPins[i]->wins.empty() != w[i].empty()) DirtyAll();
        if (w[i].empty()) gPins[i]->alert = false;
        gPins[i]->wins = w[i];
    }
    HWND fg = GetForegroundWindow(); wchar_t cn[64] = L""; RECT fr{}; LONG style = 0;
    if (fg) { GetClassNameW(fg, cn, 64); GetWindowRect(fg, &fr); style = GetWindowLongW(fg, GWL_STYLE); }
    bool desk = !wcscmp(cn, L"Progman") || !wcscmp(cn, L"WorkerW") || !wcscmp(cn, L"Shell_TrayWnd");
    for (auto& d : gDocks) {
        RECT b = BarRect(*d), t; d->covered = false;
        for (auto& r : st.rects) if (IntersectRect(&t, &r, &b)) { d->covered = true; break; }
        // a full-screen game or video: no dock, and no accidental edge pushes
        d->full = fg && !desk && (style & WS_CAPTION) != WS_CAPTION && IsWindowVisible(fg) && fr.left <= d->mon.left && fr.top <= d->mon.top && fr.right >= d->mon.right && fr.bottom >= d->mon.bottom;
        Evaluate(*d);
    }
}

// ---------------------------------------------------------------- the icon in the hand, and the puff
static struct Fx { HWND h = nullptr; Img pic; int size = 0; bool drag = false, off = false; double puff = -9; POINT at{}; uint32_t tint = 0; } gFx;
static bool FxFrame(double now) {   // true while it moves
    double t = (now - gFx.puff) / .5; bool p = t >= 0 && t < 1;
    if (!gFx.drag && !p) { if (gFx.h && IsWindowVisible(gFx.h)) ShowWindow(gFx.h, SW_HIDE); return false; }
    int n = std::max(64, gFx.size * 3); if (gFx.drag) GetCursorPos(&gFx.at);
    BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), n, -n, 1, 32, BI_RGB}; uint32_t* px;
    HDC dc = CreateCompatibleDC(nullptr); HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**)&px, nullptr, 0), old = (HBITMAP)SelectObject(dc, bm);
    memset(px, 0, size_t(n) * n * 4); Surf f{n, n, px}; float c = n / 2.f;
    if (gFx.drag) Draw(f, gFx.pic, std::round(c - gFx.pic.w / 2.f), std::round(c - gFx.pic.h / 2.f), (float)gFx.pic.w, (float)gFx.pic.h, gFx.off ? .5f : .95f);
    else for (int i = 0; i < 12; i++) {   // soft bits of the icon's colour, flying out
        float a = i * .5236f + (i & 1) * .22f, sp = .55f + .45f * ((i * 7) % 5) / 4.f, q = float(1 - (1 - t) * (1 - t)), R = gFx.size * (.15f + sp * q);
        Disc(f, c + std::cos(a) * R, c + std::sin(a) * R, gFx.size * (.17f * float(1 - t) + .03f), i % 3 ? gFx.tint : 0xFFFFFFFF, float(1 - t) * .8f, gFx.size * .08f);
    }
    POINT o{gFx.at.x - n / 2, gFx.at.y - n / 2}, z{}; SIZE sz{n, n}; BLENDFUNCTION b{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(gFx.h, nullptr, &o, &sz, dc, &z, 0, &b, ULW_ALPHA);
    if (!IsWindowVisible(gFx.h)) SetWindowPos(gFx.h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SelectObject(dc, old); DeleteObject(bm); DeleteDC(dc); return true;
}

// One step of everything that moves. True while something still does.
static bool Tick() {
    double now = Now(); float dt = std::min(.034f, float(now - gLast)); gLast = now; bool busy = FxFrame(now);
    auto to = [&](float& v, float t, float speed, float snap) { if (v == t) return false; v += (t - v) * (1 - std::exp(-dt * speed)); if (std::fabs(v - t) < snap) v = t; return true; };
    for (auto& dp : gDocks) {
        Dock& d = *dp; bool mv = false; float st = d.want ? 1.f : 0.f;
        if (d.slide != st) { d.slide = st > d.slide ? std::min(1.f, d.slide + dt / .2f) : std::max(0.f, d.slide - dt / .16f); mv = true; }
        mv |= to(d.mag, d.over && gDrag < 0 && !gExt ? 1.f : 0.f, 15, .004f);
        if (d.slot.size() != gPins.size() + 1) d.slot.assign(gPins.size() + 1, 0);
        for (size_t i = 0; i < d.slot.size(); i++) mv |= to(d.slot[i], (int)i == d.dropAt ? d.base + d.gap : 0.f, 20, .4f);
        if (d.hot >= (int)gPins.size()) d.hot = -1;
        if (d.hot >= 0) d.lastHot = d.hot;
        if (d.lastHot >= (int)gPins.size()) d.lastHot = -1;
        mv |= to(d.glow, gCfg.hover == HV_GLOW && d.hot >= 0 ? 1.f : 0.f, 12, .01f);
        if (d.slide <= 0) {   // hidden: put the window and its memory away
            if (d.shown) { ShowWindow(d.h, SW_HIDE); d.shown = false; FreeBits(d); d.over = false; d.hot = -1; SetTimer(gCtl, T_TRIM, 3000, nullptr); }
            d.dirty = false; busy |= mv; continue;
        }
        if (now - d.ripple < .55) mv = true;
        for (auto& p : gPins) if (now - p->hop < .42 * p->hops || (gCfg.launch == L_BOUNCE && now - p->launch < 1.84)) mv = true;
        if (mv || d.dirty) Present(d);
        if (!d.shown) { d.shown = true; SetWindowPos(d.h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW); }
        busy |= mv;
    }
    if (!busy) for (auto& d : gDocks) if (d->shown) Present(*d);   // the last frame, exactly at rest
    return busy;
}

// ================================================================ doing things
static void Launch(const Pin& p, const wstring& extra = L"") {
    if (p.Flow()) {   // its steps, on a thread of their own (a step can wait a while)
        CloseHandle(CreateThread(nullptr, 0, [](LPVOID a) -> DWORD { std::unique_ptr<wstring> f((wstring*)a); CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE); RunWorkflow(*f); CoUninitialize(); return 0; },
            new wstring(WorkflowFile(p.target.substr(9))), 0, nullptr));
        return;
    }
    struct J { wstring t, a, d; }; auto j = new J{p.target, p.args, p.dir}; if (!extra.empty()) j->a += (j->a.empty() ? L"" : L" ") + extra;
    AllowSetForegroundWindow(ASFW_ANY);
    CloseHandle(CreateThread(nullptr, 0, [](LPVOID a) -> DWORD {
        std::unique_ptr<J> j((J*)a); CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        SHELLEXECUTEINFOW si{}; si.cbSize = sizeof si; si.fMask = SEE_MASK_NOASYNC; si.lpFile = j->t.c_str(); si.nShow = SW_SHOWNORMAL;
        si.lpParameters = j->a.empty() ? nullptr : j->a.c_str(); si.lpDirectory = j->d.empty() ? nullptr : j->d.c_str();
        ShellExecuteExW(&si); CoUninitialize(); return 0; }, j, 0, nullptr));
}
static void Activate(HWND h) { if (IsIconic(h)) ShowWindowAsync(h, SW_RESTORE); SetForegroundWindow(h); }
static void Click(Dock& d, int i, bool fresh) {
    Pin& p = *gPins[i]; if (p.Sep()) return;
    d.dirty = true; p.alert = false; if (gCfg.launch == L_RIPPLE) { d.ripple = Now(); d.ripU = Layout(d)[i].u; }
    p.wins.erase(std::remove_if(p.wins.begin(), p.wins.end(), [](HWND h) { return !IsWindow(h); }), p.wins.end());
    if (!p.wins.empty() && !fresh) {   // open: bring it forward; already in front: put it away, or go to its next window
        HWND fg = GetForegroundWindow(); bool mine = std::count(p.wins.begin(), p.wins.end(), fg) > 0;
        if (!mine) Activate(p.wins[0]); else if (p.wins.size() == 1) ShowWindowAsync(fg, SW_MINIMIZE); else Activate(p.wins.back());
        SetTimer(gCtl, T_SCAN, 150, nullptr); return;
    }
    p.launch = Now(); Launch(p);
}
static int MoveIndex(int from, int before) { return before > from ? before - 1 : before; }   // where it ends up once taken out
static void MovePin(int from, int before) { auto p = gPins[from]; gPins.erase(gPins.begin() + from); gPins.insert(gPins.begin() + MoveIndex(from, before), p); }
static void PinsChanged() { SavePins(); for (auto& d : gDocks) d->hot = d->dropOn = d->dropAt = -1; Refit(); Scan(); Wake(); }
static void Remove(int i) {
    gGone = gPins[i]; gGoneAt = i; gGoneTill = Now() + 6; gPins.erase(gPins.begin() + i); PinsChanged();
    for (auto& d : gDocks) if (d->want) d->hold = std::max(d->hold, gGoneTill);
    SetTimer(gCtl, T_LEAVE, 6050, nullptr);
}
static void Undo() {
    if (!gGone) return;
    gPins.insert(gPins.begin() + std::min<size_t>(gGoneAt, gPins.size()), gGone); gGone->hop = Now(); gGone->hops = 1; gGone = nullptr; PinsChanged();
}
static void Insert(int at, PinP p) {
    for (size_t i = 0; i < gPins.size(); i++) if (!p->Sep() && Lower(gPins[i]->target) == Lower(p->target) && gPins[i]->args == p->args) {   // already there: just move it
        gPins[i]->hop = Now(); gPins[i]->hops = 1; MovePin((int)i, at); PinsChanged(); return; }
    p->hop = Now(); p->hops = 1; gPins.insert(gPins.begin() + std::min<size_t>(at, gPins.size()), p); PinsChanged();
}

// ---------------------------------------------------------------- things dropped on the dock
static wstring ItemName(IShellItem* it, SIGDN k) { PWSTR p; wstring s; if (SUCCEEDED(it->GetDisplayName(k, &p))) { s = p; CoTaskMemFree(p); } return s; }
static PinP PinFromItem(IShellItem* it) {
    auto p = std::make_shared<Pin>(); p->name = ItemName(it, SIGDN_NORMALDISPLAY); SFGAOF a = 0; it->GetAttributes(SFGAO_FILESYSTEM | SFGAO_FOLDER, &a);
    wstring path = ItemName(it, SIGDN_DESKTOPABSOLUTEPARSING); if (path.empty()) return nullptr;
    if (!(a & SFGAO_FILESYSTEM)) {
        // an app from Start or Windows' list of apps comes as its bare id; anything else has a place (::{...}) or an address
        if (Starts(Lower(path), L"::{4234d49b-0245-4df3-b780-3893943456e1}\\")) path = path.substr(path.find(L'\\') + 1);
        p->target = Starts(path, L"::") ? L"shell:" + path : path.find(L"://") != wstring::npos || Starts(Lower(path), L"shell:") ? path : L"shell:AppsFolder\\" + path;
        return p;
    }
    p->target = path; wstring e = Ext(p->name); if (e == L".lnk" || e == L".exe" || e == L".url") p->name = Stem(p->name);
    if (Ext(path) != L".lnk") return p;
    IShellLinkW* l = nullptr; IPersistFile* pf = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&l)) && SUCCEEDED(l->QueryInterface(IID_IPersistFile, (void**)&pf)) && SUCCEEDED(pf->Load(path.c_str(), STGM_READ))) {
        wchar_t b[2048] = L"", x[2048] = L""; int idx = 0; l->GetPath(b, 2048, nullptr, 0);
        if (*b) {   // pin what the shortcut opens, so deleting the shortcut doesn't break the pin
            p->target = b; if (SUCCEEDED(l->GetArguments(x, 2048))) p->args = x;
            if (SUCCEEDED(l->GetWorkingDirectory(x, 2048))) p->dir = x;
            if (SUCCEEDED(l->GetIconLocation(x, 2048, &idx)) && *x) p->icon = wstring(x) + L"," + std::to_wstring(idx);
        } else {    // a Store app's shortcut names its app id; anything else keeps the shortcut itself
            IPropertyStore* ps = nullptr;
            if (SUCCEEDED(l->QueryInterface(IID_IPropertyStore, (void**)&ps))) {
                PROPVARIANT v; PropVariantInit(&v); if (SUCCEEDED(ps->GetValue(kAppId, &v)) && v.vt == VT_LPWSTR && wcschr(v.pwszVal, L'!')) p->target = L"shell:AppsFolder\\" + wstring(v.pwszVal);
                PropVariantClear(&v); ps->Release(); }
        }
    }
    if (pf) pf->Release();
    if (l) l->Release();
    return p;
}
static std::vector<wstring> FilesFromData(IDataObject* o) {
    std::vector<wstring> v; FORMATETC f{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; STGMEDIUM m;
    if (FAILED(o->GetData(&f, &m))) return v;
    HDROP h = (HDROP)m.hGlobal; UINT n = DragQueryFileW(h, 0xFFFFFFFF, nullptr, 0);
    for (UINT i = 0; i < n && i < 60; i++) { wchar_t b[2048]; if (DragQueryFileW(h, i, b, 2048)) v.push_back(b); }
    ReleaseStgMedium(&m); return v;
}
static std::vector<PinP> PinsFromData(IDataObject* o) {
    std::vector<PinP> v; FORMATETC f{(CLIPFORMAT)RegisterClipboardFormatW(L"UniformResourceLocatorW"), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; STGMEDIUM m;
    if (SUCCEEDED(o->GetData(&f, &m))) {   // a link from a browser
        if (auto s = (const wchar_t*)GlobalLock(m.hGlobal)) {
            wstring u(s, wcsnlen(s, GlobalSize(m.hGlobal) / 2)); GlobalUnlock(m.hGlobal);
            if (Starts(Lower(u), L"http://") || Starts(Lower(u), L"https://")) {
                auto p = std::make_shared<Pin>(); p->target = u; size_t a = u.find(L"//") + 2; p->name = u.substr(a, u.find_first_of(L"/?#", a) - a);
                if (Starts(p->name, L"www.")) p->name = p->name.substr(4);
                v.push_back(p);
            }
        }
        ReleaseStgMedium(&m); if (!v.empty()) return v;
    }
    IShellItemArray* arr = nullptr;
    if (SUCCEEDED(SHCreateShellItemArrayFromDataObject(o, IID_IShellItemArray, (void**)&arr))) {
        DWORD n = 0; arr->GetCount(&n);
        for (DWORD i = 0; i < n && i < 60; i++) { IShellItem* it; if (SUCCEEDED(arr->GetItemAt(i, &it))) { if (auto p = PinFromItem(it)) v.push_back(p); it->Release(); } }
        arr->Release();
    }
    return v;
}
static bool IsPicture(const wstring& f) { wstring e = Ext(f); return e == L".png" || e == L".ico" || e == L".jpg" || e == L".jpeg" || e == L".bmp"; }
static bool TakesFiles(const Pin& p) { return !p.Sep() && Ext(p.target) == L".exe" && ChromeAppId(p.args).empty(); }
struct Target : IDropTarget {
    LONG ref = 1; Dock* d; bool docs = false, pic = false;   // docs: documents an app could open (not programs, shortcuts or folders)
    explicit Target(Dock* x) : d(x) {}
    virtual ~Target() {}
    STDMETHODIMP QueryInterface(REFIID i, void** v) override { if (i == IID_IUnknown || i == IID_IDropTarget) { *v = this; AddRef(); return S_OK; } *v = nullptr; return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return ++ref; }
    STDMETHODIMP_(ULONG) Release() override { LONG r = --ref; if (!r) delete this; return r; }
    STDMETHODIMP DragEnter(IDataObject* o, DWORD k, POINTL p, DWORD* e) override {
        gExt = true; d->forced = true; auto f = FilesFromData(o); docs = !f.empty(); pic = f.size() == 1 && IsPicture(f[0]);
        for (auto& x : f) { DWORD a = GetFileAttributesW(x.c_str()); wstring t = Ext(x); if ((a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) || t == L".exe" || t == L".lnk" || t == L".url" || t == L".appref-ms") docs = false; }
        Evaluate(*d); return DragOver(k, p, e);
    }
    STDMETHODIMP DragOver(DWORD k, POINTL p, DWORD* e) override {
        POINT o = Origin(*d); float u = float(d->Horz() ? p.x - o.x : p.y - o.y); int at = DropSlot(*d, u), on = -1;
        if (docs) {   // the middle of an app's icon opens the file with it (with Alt: a picture becomes its icon); between icons pins it
            auto c = Layout(*d);
            for (size_t i = 0; i < c.size(); i++) if (std::fabs(u - c[i].u) < d->base * .36f && (((k & MK_ALT) && pic && !gPins[i]->Sep()) || TakesFiles(*gPins[i]))) on = (int)i;
        }
        if (on >= 0 || gCfg.locked) at = -1;
        if (at != d->dropAt || on != d->dropOn) { d->dropAt = at; d->dropOn = on; d->dirty = true; Wake(); }
        // never "move": the original stays where it is
        *e = at < 0 && on < 0 ? DROPEFFECT_NONE : *e & DROPEFFECT_LINK ? DROPEFFECT_LINK : *e & DROPEFFECT_COPY ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    STDMETHODIMP DragLeave() override {
        gExt = false; d->dropAt = d->dropOn = -1; d->forced = false; d->hold = std::max(d->hold, Now() + .5); d->dirty = true; SetTimer(gCtl, T_LEAVE, 520, nullptr); Wake(); return S_OK;
    }
    void Take(IDataObject* o, DWORD k) {
        int at = d->dropAt, on = d->dropOn;
        if (on >= 0 && on < (int)gPins.size()) {
            auto f = FilesFromData(o); if (f.empty()) return;
            if ((k & MK_ALT) && pic) { gPins[on]->icon = f[0]; gPins[on]->pic.clear(); gPins[on]->hop = Now(); PinsChanged(); }
            else { wstring a; for (auto& x : f) a += (a.empty() ? L"\"" : L" \"") + x + L"\""; gPins[on]->launch = Now(); Launch(*gPins[on], a); }
        } else if (at >= 0) for (auto& p : PinsFromData(o)) Insert(at++, p);
    }
    STDMETHODIMP Drop(IDataObject* o, DWORD k, POINTL p, DWORD* e) override { DragOver(k, p, e); Take(o, k); return DragLeave(); }
};

// ---------------------------------------------------------------- menus and small dialogs
static INT_PTR CALLBACK AskProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    static wstring* s;
    if (m == WM_INITDIALOG) { s = (wstring*)l; SetDlgItemTextW(h, 10, s->c_str()); SendDlgItemMessageW(h, 10, EM_SETSEL, 0, -1); SetForegroundWindow(h); return TRUE; }
    if (m == WM_COMMAND && LOWORD(w) == IDOK) { wchar_t b[256]; GetDlgItemTextW(h, 10, b, 256); *s = b; EndDialog(h, 1); return TRUE; }
    if (m == WM_COMMAND && LOWORD(w) == IDCANCEL) { EndDialog(h, 0); return TRUE; }
    return FALSE;
}
static bool Ask(const wchar_t* title, wstring& text) {   // a one-line box, built in memory
    std::vector<WORD> t; auto dw = [&](DWORD v) { t.push_back(LOWORD(v)); t.push_back(HIWORD(v)); }; auto str = [&](const wchar_t* s) { do t.push_back(*s); while (*s++); };
    auto item = [&](DWORD st, int x, int y, int w, int h, WORD id, WORD cls, const wchar_t* s) {
        if (t.size() & 1) t.push_back(0);
        dw(st | WS_CHILD | WS_VISIBLE | WS_TABSTOP); dw(0); for (int v : {x, y, w, h}) t.push_back((WORD)v);
        t.push_back(id); t.push_back(0xFFFF); t.push_back(cls); str(s); t.push_back(0); };
    dw(DS_SETFONT | DS_CENTER | DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU); dw(WS_EX_TOPMOST); t.push_back(3);
    for (int v : {0, 0, 200, 50}) t.push_back((WORD)v);
    t.push_back(0); t.push_back(0); str(title); t.push_back(9); str(L"Segoe UI");
    item(ES_AUTOHSCROLL | WS_BORDER, 8, 8, 184, 13, 10, 0x0081, L""); item(BS_DEFPUSHBUTTON, 88, 29, 50, 14, IDOK, 0x0080, L"OK"); item(0, 142, 29, 50, 14, IDCANCEL, 0x0080, L"Cancel");
    return DialogBoxIndirectParamW(gInst, (DLGTEMPLATE*)t.data(), gCtl, AskProc, (LPARAM)&text) == 1;
}
static wstring PickFile(const wchar_t* title, const wchar_t* filter) {
    wchar_t b[2048] = L""; OPENFILENAMEW o{}; o.lStructSize = sizeof o; o.hwndOwner = gCtl; o.lpstrFilter = filter; o.lpstrFile = b; o.nMaxFile = 2048; o.lpstrTitle = title;
    o.Flags = OFN_FILEMUSTEXIST | OFN_NODEREFERENCELINKS | OFN_NOCHANGEDIR; SetForegroundWindow(gCtl); return GetOpenFileNameW(&o) ? b : L"";
}
static void Pick(HMENU into, const wchar_t* title, int id, int now, std::initializer_list<const wchar_t*> names) {
    HMENU m = CreatePopupMenu(); int i = 0; for (auto n : names) { AppendMenuW(m, MF_STRING | (i == now ? MF_CHECKED : 0), id + i, n); i++; }
    AppendMenuW(into, MF_POPUP, (UINT_PTR)m, title);
}
static void PickNum(HMENU into, const wchar_t* title, int id, int now, const int* v, int n, const wchar_t* unit) {
    HMENU m = CreatePopupMenu(); for (int i = 0; i < n; i++) AppendMenuW(m, MF_STRING | (v[i] == now ? MF_CHECKED : 0), id + i, (std::to_wstring(v[i]) + unit).c_str());
    AppendMenuW(into, MF_POPUP, (UINT_PTR)m, title);
}
// The settings window (a Flutter app) beside DockIt.exe, or "" if it isn't there.
static wstring SettingsWindow() {
    wchar_t b[1024]; GetModuleFileNameW(nullptr, b, 1024); wstring w = DirOf(b) + L"\\DockItSettings\\DockItSettings.exe";
    return GetFileAttributesW(w.c_str()) != INVALID_FILE_ATTRIBUTES ? w : L"";
}
static bool OpenSettings() { wstring w = SettingsWindow(); return !w.empty() && (INT_PTR)ShellExecuteW(nullptr, nullptr, w.c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32; }
static bool PartOfUtilMax() { wchar_t b[1024]; GetModuleFileNameW(nullptr, b, 1024); return GetFileAttributesW((DirOf(b) + L"\\UtilMax.exe").c_str()) != INVALID_FILE_ATTRIBUTES; }
static const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static bool StartsWithWindows() { return !RegStr(HKEY_CURRENT_USER, kRunKey, L"DockIt").empty(); }
static void Reveal(Dock& d, double secs);

// The right-click menu: the pin's own part, then DockIt's settings. From the tray icon (d null) it is the settings only.
static void Menu(Dock* d, int i) {
    enum { OPEN = 1, FRESH, WHERE, NAME, ICON, PLAIN, GONE, ADD, SEP, APPS, UNDO, LOCK, LABELS, DOTS, SHADOW, QUIT, SHOW, WINDOW, PUSH, HOTKEY, PUFF, BOOT, NOTRAY, STRETCH, SNAP,
        EDGE = 100, ALIGN = 110, HIDE = 120, SIZE = 130, THEME = 140, HOVER = 150, LAUNCH = 160, SCREENS = 170, OFFSET = 180, GAP = 190, OPAC = 300, MAG = 310, REFL = 320, WINS = 1000 };
    static const int sizes[] = {24, 32, 40, 48, 56, 64, 80}, offs[] = {0, 4, 8, 12, 16, 24, 32}, gaps[] = {2, 4, 8, 12, 16}, ops[] = {50, 70, 80, 90, 100}, mags[] = {130, 160, 200, 250}, refl[] = {0, 20, 35, 50};
    bool win = !SettingsWindow().empty();
    HMENU m = CreatePopupMenu(), s = m; PinP p = i >= 0 ? gPins[i] : nullptr; auto chk = [](int v) { return UINT(MF_STRING | (v ? MF_CHECKED : 0)); };
    if (p) {
        if (!p->Sep()) {
            AppendMenuW(m, MF_STRING, OPEN, p->wins.empty() ? L"Open" : L"Show"); if (!p->wins.empty()) AppendMenuW(m, MF_STRING, FRESH, L"Open another window");
            if (p->wins.size() > 1) {
                HMENU w = CreatePopupMenu();
                for (size_t k = 0; k < p->wins.size() && k < 30; k++) { wchar_t b[64] = L""; GetWindowTextW(p->wins[k], b, 64); wstring q; for (wchar_t c : wstring(b)) { q += c; if (c == L'&') q += c; } AppendMenuW(w, MF_STRING, WINS + k, q.c_str()); }
                AppendMenuW(m, MF_POPUP, (UINT_PTR)w, L"Windows");
            }
            if (p->target.size() > 2 && p->target[1] == L':') AppendMenuW(m, MF_STRING, WHERE, L"Open file location");
            AppendMenuW(m, MF_SEPARATOR, 0, nullptr); AppendMenuW(m, MF_STRING, NAME, L"Rename..."); AppendMenuW(m, MF_STRING, ICON, L"Change icon...");
            if (!p->icon.empty()) AppendMenuW(m, MF_STRING, PLAIN, L"Use the app's own icon");
        }
        AppendMenuW(m, UINT(MF_STRING | (gCfg.locked ? MF_GRAYED : 0)), GONE, p->Sep() ? L"Remove divider" : L"Unpin from DockIt"); AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        s = CreatePopupMenu(); AppendMenuW(m, MF_POPUP, (UINT_PTR)s, L"DockIt");
    }
    if (!d) { AppendMenuW(s, MF_STRING, SHOW, L"Show the dock"); if (win) AppendMenuW(s, MF_STRING, WINDOW, L"Settings..."); AppendMenuW(s, MF_SEPARATOR, 0, nullptr); }
    else if (win) { AppendMenuW(s, MF_STRING, WINDOW, L"Settings..."); AppendMenuW(s, MF_SEPARATOR, 0, nullptr); }
    if (gGone) AppendMenuW(s, MF_STRING, UNDO, (L"Put back " + gGone->name).c_str());
    AppendMenuW(s, MF_STRING, ADD, L"Pin a program or file..."); AppendMenuW(s, MF_STRING, APPS, L"Show all apps (drag them here)"); AppendMenuW(s, MF_STRING, SEP, L"Add a divider here"); AppendMenuW(s, MF_SEPARATOR, 0, nullptr);
    Pick(s, L"Position", EDGE, gCfg.edge, {L"Bottom", L"Top", L"Left", L"Right"}); AppendMenuW(s, chk(gCfg.stretch), STRETCH, L"Fill the width"); AppendMenuW(s, chk(gCfg.snap), SNAP, L"Drag to a screen edge to open there");
    if (!gCfg.stretch) Pick(s, L"Align", ALIGN, gCfg.align, {L"Start", L"Centre", L"End"});
    Pick(s, L"Show on", SCREENS, gCfg.screens, {L"Every screen", L"Main screen only"}); PickNum(s, L"Distance from the edge", OFFSET, gCfg.offset, offs, 7, L" px");
    AppendMenuW(s, MF_SEPARATOR, 0, nullptr);
    Pick(s, L"Hide", HIDE, gCfg.hide, {L"When an app fills the screen", L"Always: push the edge to show it", L"Never", L"Never, and windows stop above it"});
    AppendMenuW(s, chk(gCfg.push), PUSH, L"Push the edge to show it"); AppendMenuW(s, chk(gCfg.hotkey), HOTKEY, L"Ctrl+Alt+Space shows it");
    AppendMenuW(s, MF_SEPARATOR, 0, nullptr);
    PickNum(s, L"Icon size", SIZE, gCfg.icon, sizes, 7, L" px"); PickNum(s, L"Space between icons", GAP, gCfg.gap, gaps, 5, L" px");
    Pick(s, L"Theme", THEME, gCfg.theme, {L"Night", L"Light", L"Clear", L"Pulse", L"Accent colour"}); PickNum(s, L"How solid the bar is", OPAC, gCfg.opacity, ops, 5, L" %"); PickNum(s, L"Reflection", REFL, gCfg.reflect, refl, 4, L" %");
    Pick(s, L"When I point at an app", HOVER, gCfg.hover, {L"Nothing", L"Magnify", L"Bounce", L"Glow"}); PickNum(s, L"Magnified size", MAG, gCfg.mag, mags, 4, L" %");
    Pick(s, L"When I open an app", LAUNCH, gCfg.launch, {L"Nothing", L"Bounce", L"Ripple"});
    AppendMenuW(s, chk(gCfg.labels), LABELS, L"Show names"); AppendMenuW(s, chk(gCfg.dots), DOTS, L"Dot under open apps"); AppendMenuW(s, chk(gCfg.shadows), SHADOW, L"Icon shadows");
    AppendMenuW(s, chk(gCfg.puff), PUFF, L"Puff when I unpin"); AppendMenuW(s, chk(gCfg.locked), LOCK, L"Lock the pins");
    AppendMenuW(s, MF_SEPARATOR, 0, nullptr);
    if (!PartOfUtilMax()) AppendMenuW(s, chk(StartsWithWindows()), BOOT, L"Start with Windows");   // (with UtilMax, UtilMax starts it)
    if (!d) AppendMenuW(s, MF_STRING, NOTRAY, L"Hide this icon (right-click the dock for these)");
    AppendMenuW(s, MF_STRING, QUIT, L"Turn off DockIt");
    POINT pt; GetCursorPos(&pt); gMenu = true; SetTimer(gCtl, T_FRAME, 15, nullptr); SetForegroundWindow(gCtl);   // (the menu has its own message loop: the timer keeps us drawing)
    int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | (!d ? 0 : gCfg.edge == E_BOTTOM ? TPM_BOTTOMALIGN : TPM_TOPALIGN), pt.x, pt.y, 0, gCtl, nullptr); PostMessageW(gCtl, WM_NULL, 0, 0); DestroyMenu(m);
    int at = i >= 0 ? i : (int)gPins.size(); if (p) { auto f = std::find(gPins.begin(), gPins.end(), p); if (f == gPins.end()) c = 0; else i = at = int(f - gPins.begin()); }
    switch (c) {
    case 0: break;
    case OPEN: Click(*d, i, false); break;
    case FRESH: Click(*d, i, true); break;
    case SHOW: for (auto& x : gDocks) Reveal(*x, 3); break;
    case WINDOW: OpenSettings(); break;
    case PUSH: SetCfg(&Cfg::push, !gCfg.push); break;
    case HOTKEY: SetCfg(&Cfg::hotkey, !gCfg.hotkey); break;
    case PUFF: SetCfg(&Cfg::puff, !gCfg.puff); break;
    case STRETCH: SetCfg(&Cfg::stretch, !gCfg.stretch); break;
    case SNAP: SetCfg(&Cfg::snap, !gCfg.snap); break;
    case NOTRAY: SetCfg(&Cfg::tray, 0); break;
    case BOOT: {
        wchar_t b[1024]; GetModuleFileNameW(nullptr, b, 1024); wstring v = wstring(L"\"") + b + L"\"";
        if (StartsWithWindows()) RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, L"DockIt"); else RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, L"DockIt", REG_SZ, v.c_str(), DWORD((v.size() + 1) * 2));
        break; }
    case WHERE: if (PIDLIST_ABSOLUTE id = ILCreateFromPathW(p->target.c_str())) { SHOpenFolderAndSelectItems(id, 0, nullptr, 0); ILFree(id); } break;
    case NAME: { wstring n = p->name; if (Ask(L"Name in the dock", n) && !n.empty()) { p->name = n; for (auto& x : gDocks) x->labelOf.clear(); DirtyAll(); SavePins(); } break; }
    case ICON: { wstring f = PickFile(L"Choose an icon", L"Icons and pictures\0*.ico;*.png;*.jpg;*.jpeg;*.bmp;*.exe\0"); if (!f.empty()) { p->icon = f; p->pic.clear(); PinsChanged(); } break; }
    case PLAIN: p->icon.clear(); p->pic.clear(); PinsChanged(); break;
    case GONE: Remove(i); break;
    case UNDO: Undo(); break;
    case ADD: {
        wstring f = PickFile(L"Pin to DockIt", L"Programs and shortcuts\0*.exe;*.lnk\0Any file\0*.*\0"); IShellItem* it;
        if (!f.empty() && SUCCEEDED(SHCreateItemFromParsingName(f.c_str(), nullptr, IID_IShellItem, (void**)&it))) { if (auto n = PinFromItem(it)) Insert(at, n); it->Release(); } break; }
    case APPS: ShellExecuteW(nullptr, nullptr, L"explorer.exe", L"shell:AppsFolder", nullptr, SW_SHOWNORMAL); break;
    case SEP: { auto n = std::make_shared<Pin>(); n->name = L"Divider"; n->target = L"|"; Insert(at, n); break; }
    case LOCK: SetCfg(&Cfg::locked, !gCfg.locked); break;
    case LABELS: SetCfg(&Cfg::labels, !gCfg.labels); break;
    case DOTS: SetCfg(&Cfg::dots, !gCfg.dots); break;
    case SHADOW: SetCfg(&Cfg::shadows, !gCfg.shadows); break;
    case QUIT: PostMessageW(gCtl, WM_CLOSE, 0, 0); break;
    default:
        if (c >= WINS) { if (p && c - WINS < (int)p->wins.size()) Activate(p->wins[c - WINS]); }
        else if (c >= REFL) SetCfg(&Cfg::reflect, refl[c - REFL]);
        else if (c >= MAG) SetCfg(&Cfg::mag, mags[c - MAG]);
        else if (c >= OPAC) SetCfg(&Cfg::opacity, ops[c - OPAC]);
        else if (c >= GAP) SetCfg(&Cfg::gap, gaps[c - GAP]);
        else if (c >= OFFSET) SetCfg(&Cfg::offset, offs[c - OFFSET]);
        else if (c >= SCREENS) SetCfg(&Cfg::screens, c - SCREENS);
        else if (c >= LAUNCH) SetCfg(&Cfg::launch, c - LAUNCH);
        else if (c >= HOVER) SetCfg(&Cfg::hover, c - HOVER);
        else if (c >= THEME) SetCfg(&Cfg::theme, c - THEME);
        else if (c >= SIZE) SetCfg(&Cfg::icon, sizes[c - SIZE]);
        else if (c >= HIDE) SetCfg(&Cfg::hide, c - HIDE);
        else if (c >= ALIGN) SetCfg(&Cfg::align, c - ALIGN);
        else if (c >= EDGE) SetCfg(&Cfg::edge, c - EDGE);
    }
    gMenu = false; KillTimer(gCtl, T_FRAME); POINT q; GetCursorPos(&q); HWND under = WindowFromPoint(q);
    for (auto& x : gDocks) if (under != x->h) { x->over = false; x->hot = -1; x->dirty = true; }
    SetTimer(gCtl, T_LEAVE, 400, nullptr);
}

// ================================================================ windows
static Dock* Of(HWND h) { return (Dock*)GetWindowLongPtrW(h, GWLP_USERDATA); }
static struct { int pin = -1; POINT at{}; } gPress;
#include "snap.h"

static Dock* DockAt(POINT p, float& u) {   // the dock whose bar the point is close to
    for (auto& d : gDocks) if (PtInRect(&d->mon, p) && d->shown) {
        RECT b = BarRect(*d); POINT o = Origin(*d); InflateRect(&b, d->base * 2, d->base); u = float(d->Horz() ? p.x - o.x : p.y - o.y);
        if (!d->Horz()) { b = BarRect(*d); InflateRect(&b, d->base, d->base * 2); }
        if (PtInRect(&b, p)) return d.get();
    }
    return nullptr;
}
static void DragMove() {
    POINT p; GetCursorPos(&p); float u = 0; Dock* on = DockAt(p, u);
    for (auto& d : gDocks) { int at = d.get() == on ? DropSlot(*d, u) : -1; if (at != d->dropAt) { d->dropAt = at; d->dirty = true; } }
    SnapTrack(on || !Snappable(*gPins[gDrag]) ? nullptr : &p); gFx.off = !on && !gSnap.hit.any;   // (faded: it would be unpinned)
}
static void DragStart(Dock& d) {
    gDrag = gPress.pin; Pin& x = *gPins[gDrag]; auto f = x.pic.find(d.base); gFx.size = d.base; gFx.pic = f == x.pic.end() ? Img() : f->second; gFx.drag = true; gFx.off = false;
    if (x.Sep()) { gFx.pic = Img(3, d.base); std::fill(gFx.pic.px.begin(), gFx.pic.px.end(), 0xC0C0C0C0); }
    for (auto& e : gDocks) { e->hot = -1; if (e->slot.size() == gPins.size() + 1) e->slot[gDrag] = e->base + e->gap; }   // its place stays open until the hand moves on
}
static void DragEnd(bool commit) {
    if (gDrag < 0) return;
    int from = gDrag, to = -1; for (auto& d : gDocks) if (d->dropAt >= 0) to = d->dropAt;
    SnapHit snap = gSnap.hit; SnapHide();
    gDrag = -1; gFx.drag = false; gPress.pin = -1; ReleaseCapture(); GetCursorPos(&gFx.at);
    if (commit && to >= 0) { MovePin(from, to); PinsChanged(); }
    else if (commit && snap.any) OpenIn(gPins[from], snap.to, snap.max);   // dropped on a screen edge: open it there
    else if (commit) { if (gCfg.puff) { gFx.puff = Now(); gFx.tint = gPins[from]->tint; } Remove(from); }
    for (auto& d : gDocks) { d->dropAt = -1; d->slot.assign(gPins.size() + 1, 0); d->dirty = true; }
    Wake();
}
static LRESULT CALLBACK DockProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    Dock* d = Of(h); if (!d) return DefWindowProcW(h, m, w, l);
    POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, IDC_ARROW)); return TRUE;
    case WM_MOUSEMOVE: {
        if (gPress.pin >= 0 && gDrag < 0 && !gCfg.locked) { POINT q; GetCursorPos(&q); if (std::hypot(double(q.x - gPress.at.x), double(q.y - gPress.at.y)) > 7 * d->s) DragStart(*d); }
        if (gDrag >= 0) { DragMove(); return 0; }
        if (!d->over) { d->over = true; TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); Evaluate(*d); }
        d->mu = float(d->Horz() ? p.x : p.y); int hot = PtInRect(&d->undo, p) ? -1 : HitPin(*d, p);
        if (hot != d->hot) { d->hot = hot; if (hot >= 0 && gCfg.hover == HV_BOUNCE) { gPins[hot]->hop = Now(); gPins[hot]->hops = 1; } }
        d->dirty = true; return 0; }
    case WM_MOUSELEAVE:
        d->over = false; d->hot = -1; d->dirty = true; d->forced = false; d->hold = std::max(d->hold, Now() + .45); SetTimer(gCtl, T_LEAVE, 470, nullptr); return 0;
    case WM_LBUTTONDOWN:
        if (d->undo.right && PtInRect(&d->undo, p)) { Undo(); return 0; }
        gPress.pin = HitPin(*d, p); GetCursorPos(&gPress.at); if (gPress.pin >= 0) SetCapture(h);
        return 0;
    case WM_LBUTTONUP: {
        if (gDrag >= 0) { DragEnd(true); return 0; }
        int i = gPress.pin; gPress.pin = -1; if (GetCapture() == h) ReleaseCapture();
        if (i >= 0 && i < (int)gPins.size() && HitPin(*d, p) == i) Click(*d, i, GetKeyState(VK_SHIFT) < 0);
        return 0; }
    case WM_MBUTTONUP: { int i = HitPin(*d, p); if (i >= 0) Click(*d, i, true); return 0; }
    case WM_RBUTTONUP: if (gDrag >= 0) DragEnd(false); else Menu(d, HitPin(*d, p)); return 0;
    case WM_CAPTURECHANGED: if ((HWND)l != h) { gPress.pin = -1; DragEnd(false); } return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static Dock* gPushed;
static LRESULT CALLBACK EdgeProc(HWND h, UINT m, WPARAM w, LPARAM l) {   // a 2 px strip along the edge while the dock is hidden
    Dock* d = Of(h); if (!d) return DefWindowProcW(h, m, w, l);
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (m == WM_MOUSEMOVE && gPushed != d) { gPushed = d; TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); SetTimer(gCtl, T_EDGE, 120, nullptr); }   // a moment, so passing by doesn't count
    if (m == WM_MOUSELEAVE) { gPushed = nullptr; KillTimer(gCtl, T_EDGE); }
    return DefWindowProcW(h, m, w, l);
}
static void Reveal(Dock& d, double secs) { d.hold = std::max(d.hold, Now() + secs); Evaluate(d); SetTimer(gCtl, T_LEAVE, UINT(secs * 1000) + 50, nullptr); Wake(); }

static wstring gLayoutKey;
static void DestroyDocks() {
    for (auto& d : gDocks) {
        if (d->appbar) { APPBARDATA a{}; a.cbSize = sizeof a; a.hWnd = d->h; SHAppBarMessage(ABM_REMOVE, &a); }
        FreeBits(*d); for (HWND h : {d->h, d->edge}) if (h) { RevokeDragDrop(h); SetWindowLongPtrW(h, GWLP_USERDATA, 0); DestroyWindow(h); }
    }
    gDocks.clear(); gPushed = nullptr; gPress.pin = -1; gDrag = -1; gFx.drag = false; gExt = false;
}
static UINT DpiOf(HMONITOR m) {
    typedef HRESULT(WINAPI * F)(HMONITOR, int, UINT*, UINT*); static F f = (F)(void*)GetProcAddress(LoadLibraryW(L"shcore.dll"), "GetDpiForMonitor");
    UINT x = 96, y; if (f) f(m, 0, &x, &y);
    return x;
}
static void BuildDocks(bool force) {
    struct M { MONITORINFO mi; UINT dpi; }; std::vector<M> ms;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR h, HDC, LPRECT, LPARAM l) -> BOOL {
        M m{}; m.mi.cbSize = sizeof(MONITORINFO); m.dpi = DpiOf(h); GetMonitorInfoW(h, &m.mi); if (!gCfg.screens || (m.mi.dwFlags & MONITORINFOF_PRIMARY)) ((std::vector<M>*)l)->push_back(m);
        return TRUE; }, (LPARAM)&ms);
    bool res = gCfg.hide == H_RESERVE; wstring key; auto add = [&](const RECT& r) { for (LONG v : {r.left, r.top, r.right, r.bottom}) key += std::to_wstring(v) + L","; };
    for (auto& m : ms) { add(m.mi.rcMonitor); key += std::to_wstring(m.dpi) + L";"; if (!res) add(m.mi.rcWork); }   // (reserving space changes the work area itself)
    if (!force && key == gLayoutKey) return;
    gLayoutKey = key; DestroyDocks();
    for (auto& m : ms) {
        auto d = std::make_unique<Dock>(); d->mon = m.mi.rcMonitor; d->area = m.mi.rcWork; d->s = m.dpi / 96.f; d->want = false; Fit(*d);
        const DWORD ex = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST;
        d->h = CreateWindowExW(ex, L"DockItDock", L"DockIt", WS_POPUP, d->mon.left, d->mon.top, 1, 1, nullptr, nullptr, gInst, nullptr);
        SetWindowLongPtrW(d->h, GWLP_USERDATA, (LONG_PTR)d.get()); auto t = new Target(d.get()); RegisterDragDrop(d->h, t); t->Release();
        if (res) {   // reserve the space, so maximized windows end at the dock
            APPBARDATA a{}; a.cbSize = sizeof a; a.hWnd = d->h; a.uCallbackMessage = WM_APP + 9; a.uEdge = gCfg.edge == E_BOTTOM ? ABE_BOTTOM : gCfg.edge == E_TOP ? ABE_TOP : gCfg.edge == E_LEFT ? ABE_LEFT : ABE_RIGHT;
            int t = int(Thick(*d) + 2 * d->off); d->appbar = SHAppBarMessage(ABM_NEW, &a) != 0; a.rc = EdgeOf(d->mon, t); SHAppBarMessage(ABM_QUERYPOS, &a); a.rc = EdgeOf(a.rc, t); SHAppBarMessage(ABM_SETPOS, &a); d->area = d->mon;
            switch (gCfg.edge) { case E_BOTTOM: d->area.bottom = a.rc.bottom; break; case E_TOP: d->area.top = a.rc.top; break; case E_LEFT: d->area.left = a.rc.left; break; default: d->area.right = a.rc.right; }
        } else if (gCfg.hide != H_TOP) {
            RECT r = EdgeOf(d->area, std::max(2, int(2 * d->s))); int in = (d->Horz() ? r.right - r.left : r.bottom - r.top) / 24; if (d->Horz()) InflateRect(&r, -in, 0); else InflateRect(&r, 0, -in);   // (not the corners)
            d->edge = CreateWindowExW(ex, L"DockItEdge", L"", WS_POPUP, r.left, r.top, r.right - r.left, r.bottom - r.top, nullptr, nullptr, gInst, nullptr);
            SetLayeredWindowAttributes(d->edge, 0, 1, LWA_ALPHA); SetWindowLongPtrW(d->edge, GWLP_USERDATA, (LONG_PTR)d.get()); auto e = new Target(d.get()); RegisterDragDrop(d->edge, e); e->Release();
        }
        gDocks.push_back(std::move(d));
    }
    LoadIcons(); Scan(); Wake();
}

static UINT gShellMsg, gTaskbarMsg;
static NOTIFYICONDATAW gNid;
static void Tray(bool on) {   // left or right click: the settings menu
    if (!gNid.cbSize) {
        gNid.cbSize = sizeof gNid; gNid.hWnd = gCtl; gNid.uID = 1; gNid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; gNid.uCallbackMessage = WM_APP_TRAY;
        int n = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem()); gNid.hIcon = (HICON)LoadImageW(gInst, MAKEINTRESOURCEW(1), IMAGE_ICON, n, n, 0);
        if (!gNid.hIcon) gNid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wcscpy(gNid.szTip, L"DockIt");
    }
    Shell_NotifyIconW(on ? NIM_ADD : NIM_DELETE, &gNid);
}
static LRESULT CALLBACK CtlProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (gShellMsg && m == gShellMsg) {
        int c = int(w); HWND x = (HWND)l; auto has = [&](const PinP& p) { return std::count(p->wins.begin(), p->wins.end(), x) > 0; };
        if (c == HSHELL_WINDOWDESTROYED) gWinCache.erase(x);
        if (c == HSHELL_FLASH) { for (auto& p : gPins) if (has(p) && !p->alert && GetForegroundWindow() != x) { p->alert = true; p->hop = Now(); p->hops = 3; DirtyAll(); } }
        else if (c == HSHELL_WINDOWACTIVATED || c == HSHELL_RUDEAPPACTIVATED) { for (auto& p : gPins) if (p->alert && has(p)) { p->alert = false; DirtyAll(); } }
        if (c != HSHELL_REDRAW && c != HSHELL_FLASH) SetTimer(h, T_SCAN, 100, nullptr);   // (several come at once: look when they stop)
        return 0;
    }
    if (gTaskbarMsg && m == gTaskbarMsg) { if (gCfg.tray) Tray(true); return 0; }   // Explorer restarted
    switch (m) {
    case WM_APP_TRAY: if (l == WM_LBUTTONUP && OpenSettings()) return 0; if (l == WM_LBUTTONUP || l == WM_RBUTTONUP) Menu(nullptr, -1); return 0;   // click: the window; right-click: the menu
    case WM_TIMER:
        if (w != T_FRAME && w != T_POLL) KillTimer(h, w);
        if (w == T_SCAN || w == T_POLL || w == T_SNAP) { Scan(); if (!gPending.empty()) PlacePending(); }
        if (w == T_LEAVE) {
            double now = Now(), next = 0; if (gGone && now >= gGoneTill) { gGone = nullptr; DirtyAll(); }
            Scan(); for (auto& d : gDocks) { if (d->hold > now) next = std::max(next, d->hold - now); if (d->want && MouseInBand(*d)) next = std::max(next, .25); }   // (looked at again while it rests there)
            if (next > 0) SetTimer(h, T_LEAVE, UINT(next * 1000) + 40, nullptr);
        }
        if (w == T_EDGE && gPushed) { Dock* d = gPushed; gPushed = nullptr; Reveal(*d, 1.2); }
        if (w == T_LAYOUT) BuildDocks(false);
        if (w == T_TRIM) SetProcessWorkingSetSize(GetCurrentProcess(), SIZE_T(-1), SIZE_T(-1));
        if (w == T_FRAME) Tick();
        return 0;
    case WM_APP_PINS: if (gDrag < 0) {   // keep the pictures it already has, so nothing blinks
        auto old = gPins; LoadPins();
        for (auto& p : gPins) for (auto& o : old) if (o->target == p->target && o->icon == p->icon && !o->pic.empty()) { p->pic = o->pic; p->tint = o->tint; p->wins = o->wins; break; }
        for (auto& d : gDocks) d->hot = d->dropOn = d->dropAt = -1; Refit(); Scan(); Wake(); } return 0;
    case WM_APP_ICONS: {
        std::unique_ptr<IconJob> j((IconJob*)l); if (j->gen != gIconGen) return 0;   // a newer job is making these too
        for (size_t i = 0; i < j->pins.size(); i++) { j->pins[i]->pic.swap(j->out[i]); j->pins[i]->tint = j->tint[i]; }
        DirtyAll(); SetTimer(h, T_TRIM, 5000, nullptr); return 0; }
    case WM_APP_CFG: {
        Cfg o = gCfg; LoadCfg(); if (!memcmp(&o, &gCfg, sizeof o)) return 0;
        if (o.shadows != gCfg.shadows) for (auto& p : gPins) p->pic.clear();
        if (o.tray != gCfg.tray) Tray(gCfg.tray);
        if (o.hotkey != gCfg.hotkey) { if (gCfg.hotkey) RegisterHotKey(h, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_SPACE); else UnregisterHotKey(h, 1); }
        if (o.edge != gCfg.edge || o.hide != gCfg.hide || o.screens != gCfg.screens || gCfg.hide == H_RESERVE) BuildDocks(true); else { Refit(); Scan(); }
        return 0; }
    case WM_APP_SHOW: case WM_HOTKEY: { POINT p; GetCursorPos(&p); for (auto& d : gDocks) if (PtInRect(&d->mon, p) || gDocks.size() == 1) Reveal(*d, 3); return 0; }
    case WM_DISPLAYCHANGE: case WM_DPICHANGED: SetTimer(h, T_LAYOUT, 500, nullptr); return 0;
    case WM_SETTINGCHANGE: if (w == SPI_SETWORKAREA) SetTimer(h, T_LAYOUT, 500, nullptr); return 0;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY: if (gCfg.tray) Tray(false); DestroyDocks(); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

#include "checks.h"

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int) {
    gInst = hi; int argc; wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc); wstring a1 = argc > 1 ? argv[1] : L"";
    typedef BOOL(WINAPI * SDA)(HANDLE); if (auto f = (SDA)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")) f((HANDLE)-4);
    if (a1 == L"--quit") { if (HWND h = FindWindowW(L"DockItCtl", nullptr)) PostMessageW(h, WM_CLOSE, 0, 0); return 0; }
    ULONG_PTR gp; Gdiplus::GdiplusStartupInput gi; Gdiplus::GdiplusStartup(&gp, &gi, nullptr); OleInitialize(nullptr); LoadCfg();
    if (a1 == L"--render" || a1 == L"--selftest" || a1 == L"--match" || a1 == L"--icons" || a1 == L"--render-snap") {
        gQuiet = true; int r = a1 == L"--selftest" ? SelfTest() : a1 == L"--match" ? Matches() : a1 == L"--icons" ? Icons(argc, argv) : a1 == L"--render-snap" ? RenderSnap(argc, argv) : argc > 2 ? Render(argc, argv) : 2;
        fflush(stdout); return r; }
    if (a1 == L"--pin") {   // the settings window's "Add app": pinned the way a drop pins it, then the dock is told
        if (argc < 3) return 2; LoadPins(); IShellItem* it = nullptr; int r = 1;
        if (SUCCEEDED(SHCreateItemFromParsingName(argv[2], nullptr, IID_IShellItem, (void**)&it))) { if (auto p = PinFromItem(it)) { gPins.push_back(p); SavePins(); r = 0; } it->Release(); }
        if (HWND h = FindWindowW(L"DockItCtl", nullptr)) PostMessageW(h, WM_APP_PINS, 0, 0); return r;
    }
    if (a1 == L"--workflow") { if (argc < 3) return 2; RunWorkflow(WorkflowFile(argv[2])); return 0; }   // "Run now" in the settings window
    CreateMutexW(nullptr, TRUE, L"Local\\DockIt"); if (GetLastError() == ERROR_ALREADY_EXISTS) { if (HWND h = FindWindowW(L"DockItCtl", nullptr)) PostMessageW(h, WM_APP_SHOW, 0, 0); return 0; }
    if (HMODULE ux = LoadLibraryW(L"uxtheme.dll")) { typedef int(WINAPI * SAM)(int); if (auto f = (SAM)(void*)GetProcAddress(ux, MAKEINTRESOURCEA(135))) f(1); }   // menus follow Windows' dark mode
    WNDCLASSW wc{}; wc.hInstance = hi; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1));
    wc.lpfnWndProc = CtlProc; wc.lpszClassName = L"DockItCtl"; RegisterClassW(&wc); wc.lpfnWndProc = DockProc; wc.lpszClassName = L"DockItDock"; RegisterClassW(&wc);
    wc.lpfnWndProc = EdgeProc; wc.lpszClassName = L"DockItEdge"; RegisterClassW(&wc); wc.lpfnWndProc = DefWindowProcW; wc.lpszClassName = L"DockItFx"; RegisterClassW(&wc);
    gCtl = CreateWindowExW(WS_EX_TOOLWINDOW, L"DockItCtl", L"DockIt", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, hi, nullptr);
    gFx.h = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, L"DockItFx", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, hi, nullptr);
    gSnap.h = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, L"DockItFx", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, hi, nullptr);
    LoadPins(); BuildDocks(true);
    gTaskbarMsg = RegisterWindowMessageW(L"TaskbarCreated"); if (gCfg.tray) Tray(true);
    if (RegisterShellHookWindow(gCtl)) gShellMsg = RegisterWindowMessageW(L"SHELLHOOK");
    SetWinEventHook(EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND, nullptr, [](HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) { SetTimer(gCtl, T_SCAN, 60, nullptr); }, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    SetCoalescableTimer(gCtl, T_POLL, 2000, nullptr, 1000); if (gCfg.hotkey) RegisterHotKey(gCtl, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_SPACE);
    CloseHandle(CreateThread(nullptr, 0, [](LPVOID) -> DWORD {   // settings changed, here or in UtilMax
        HKEY k; if (RegCreateKeyExW(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_NOTIFY | KEY_READ, nullptr, &k, nullptr)) return 0;
        HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        while (!RegNotifyChangeKeyValue(k, FALSE, REG_NOTIFY_CHANGE_LAST_SET, e, TRUE)) { WaitForSingleObject(e, INFINITE); Sleep(60); PostMessageW(gCtl, WM_APP_CFG, 0, 0); }
        return 0; }, nullptr, 0, nullptr));
    MSG m; bool busy = true, quit = false;
    while (!quit) {
        if (!busy) { if (GetMessageW(&m, nullptr, 0, 0) <= 0) break; TranslateMessage(&m); DispatchMessageW(&m); }
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) { quit = true; break; } TranslateMessage(&m); DispatchMessageW(&m); }
        double t = Now(); if (!quit) busy = Tick();
        if (busy && !quit) { DwmFlush(); if (Now() - t < .009) DwmFlush(); if (Now() - t < .004) Sleep(8); }   // in step with the screen, at most ~100 times a second
    }
    OleUninitialize(); return 0;
}

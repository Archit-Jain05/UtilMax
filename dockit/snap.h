// Drag an app off the dock onto a screen edge to open it in that part of the screen, the way Windows snaps a window:
// the left or right edge for a half, a corner for a quarter, the top for a bar of layouts (or the whole screen).
// An app that is already open has its window moved there instead. Part of dockit.cpp.
#pragma once

struct Zone { float x, y, w, h; };   // a part of a screen's work area, in fractions of it
static const std::vector<std::vector<Zone>> kLayouts = {
    {{0, 0, .5f, 1}, {.5f, 0, .5f, 1}},                                                   // halves
    {{0, 0, 2 / 3.f, 1}, {2 / 3.f, 0, 1 / 3.f, 1}},                                       // two thirds and a third
    {{0, 0, 1 / 3.f, 1}, {1 / 3.f, 0, 1 / 3.f, 1}, {2 / 3.f, 0, 1 / 3.f, 1}},             // thirds
    {{0, 0, .5f, 1}, {.5f, 0, .5f, .5f}, {.5f, .5f, .5f, .5f}},                           // a half and two quarters
    {{0, 0, .5f, .5f}, {.5f, 0, .5f, .5f}, {0, .5f, .5f, .5f}, {.5f, .5f, .5f, .5f}},     // quarters
};
static RECT Part(const RECT& w, const Zone& z) {
    float W = float(w.right - w.left), H = float(w.bottom - w.top);
    return {LONG(std::lround(w.left + z.x * W)), LONG(std::lround(w.top + z.y * H)), LONG(std::lround(w.left + (z.x + z.w) * W)), LONG(std::lround(w.top + (z.y + z.h) * H))};
}
// The layouts bar, at the top of the work area, and its pictures of the layouts.
static RECT SnapBar(const RECT& work, float s) {
    int tw = int(88 * s), gap = int(10 * s), pad = int(10 * s), n = (int)kLayouts.size(), W = n * tw + (n - 1) * gap + 2 * pad, H = int(58 * s) + 2 * pad;
    int x = (work.left + work.right - W) / 2, y = work.top + int(10 * s); return {x, y, x + W, y + H};
}
static RECT Thumb(const RECT& bar, int i, float s) { int tw = int(88 * s), gap = int(10 * s), pad = int(10 * s), x = bar.left + pad + i * (tw + gap), y = bar.top + pad; return {x, y, x + tw, y + int(58 * s)}; }
static RECT ZoneIn(const RECT& t, const Zone& z, float s) { RECT r = Part(t, z); int g = std::max(1, int(2 * s)); InflateRect(&r, -g, -g); return r; }

struct SnapHit { bool any = false, bar = false, max = false; int lay = -1, zone = -1; RECT to{}; };
static bool SameHit(const SnapHit& a, const SnapHit& b) { return a.any == b.any && a.bar == b.bar && a.max == b.max && a.lay == b.lay && a.zone == b.zone && EqualRect(&a.to, &b.to); }
// Where an app dropped at p would open. barDown: the bar is showing (it stays while the mouse is on or near it).
static SnapHit SnapAt(POINT p, const RECT& mon, const RECT& work, float s, bool barDown) {
    SnapHit h; int e = std::max(2, int(6 * s)), c = int(80 * s);   // the edge band; how far a corner reaches
    bool L = p.x <= mon.left + e, R = p.x >= mon.right - 1 - e, T = p.y <= mon.top + e, B = p.y >= mon.bottom - 1 - e;
    bool corner = ((L || R) && (p.y <= mon.top + c || p.y >= mon.bottom - c)) || ((T || B) && (p.x <= mon.left + c || p.x >= mon.right - c));
    RECT bar = SnapBar(work, s), hold = bar; InflateRect(&hold, int(28 * s), int(28 * s)); hold.top = mon.top;
    if ((T && !corner) || (barDown && PtInRect(&hold, p))) {
        h.bar = true;
        for (int i = 0; i < (int)kLayouts.size(); i++) for (int k = 0; k < (int)kLayouts[i].size(); k++) {
            RECT z = ZoneIn(Thumb(bar, i, s), kLayouts[i][k], s);
            if (PtInRect(&z, p)) { h.any = true; h.lay = i; h.zone = k; h.to = Part(work, kLayouts[i][k]); return h; }
        }
        if (T) { h.any = h.max = true; h.to = work; }   // at the very top, not on a layout: the whole screen
        return h;
    }
    if (corner) { h.any = true; h.to = Part(work, {p.x < (mon.left + mon.right) / 2 ? 0.f : .5f, p.y < (mon.top + mon.bottom) / 2 ? 0.f : .5f, .5f, .5f}); }
    else if (L || R) { h.any = true; h.to = Part(work, {L ? 0.f : .5f, 0, .5f, 1}); }
    return h;
}

// ---------------------------------------------------------------- the picture of where it would go
static struct Snap { HWND h = nullptr; RECT mon{}, work{}; float s = 1; SnapHit hit; HDC dc = nullptr; HBITMAP bmp = nullptr, old = nullptr; uint32_t* bits = nullptr; int w = 0, ht = 0; } gSnap;
static void SnapFree() {
    if (gSnap.dc) { SelectObject(gSnap.dc, gSnap.old); DeleteObject(gSnap.bmp); DeleteDC(gSnap.dc); gSnap.dc = nullptr; gSnap.bmp = nullptr; gSnap.bits = nullptr; }
}
static void SnapHide() { if (gSnap.h && IsWindowVisible(gSnap.h)) ShowWindow(gSnap.h, SW_HIDE); gSnap.hit = SnapHit(); SnapFree(); }
static void SnapPaint(Surf& f);
static void SnapDraw() {
    int W = gSnap.mon.right - gSnap.mon.left, H = gSnap.mon.bottom - gSnap.mon.top; float s = gSnap.s;
    if (!gSnap.dc || gSnap.w != W || gSnap.ht != H) {
        SnapFree(); BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB};
        gSnap.dc = CreateCompatibleDC(nullptr); gSnap.bmp = CreateDIBSection(gSnap.dc, &bi, DIB_RGB_COLORS, (void**)&gSnap.bits, nullptr, 0);
        if (!gSnap.bmp) { DeleteDC(gSnap.dc); gSnap.dc = nullptr; return; }
        gSnap.old = (HBITMAP)SelectObject(gSnap.dc, gSnap.bmp); gSnap.w = W; gSnap.ht = H;
    }
    memset(gSnap.bits, 0, size_t(W) * H * 4); Surf f{W, H, gSnap.bits}; SnapPaint(f);
    POINT o{gSnap.mon.left, gSnap.mon.top}, z{}; SIZE sz{W, H}; BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(gSnap.h, nullptr, &o, &sz, gSnap.dc, &z, 0, &bf, ULW_ALPHA);
    if (!IsWindowVisible(gSnap.h)) SetWindowPos(gSnap.h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (gFx.h) SetWindowPos(gFx.h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);   // the icon in the hand stays on top
}
static void SnapPaint(Surf& f) {   // the preview and the bar, for the screen gSnap.mon
    float s = gSnap.s; const SnapHit& h = gSnap.hit;
    auto local = [&](RECT r) { OffsetRect(&r, -gSnap.mon.left, -gSnap.mon.top); return r; };
    if (h.any) {   // where the window will be: a pale pane with a bright edge, like Windows' own
        RECT t = local(h.to); InflateRect(&t, -int(6 * s), -int(6 * s));
        Box(f, (float)t.left, (float)t.top, float(t.right - t.left), float(t.bottom - t.top), 10 * s, 0xFFFFFFFF, 0xFFFFFFFF, 0, .14f);
        Box(f, (float)t.left, (float)t.top, float(t.right - t.left), float(t.bottom - t.top), 10 * s, 0, 0, 0xFFFFFFFF, .55f);
    }
    if (h.bar) {   // the layouts, each zone a tile; the one under the mouse in blue
        RECT b = local(SnapBar(gSnap.work, s));
        Box(f, (float)b.left, (float)b.top, float(b.right - b.left), float(b.bottom - b.top), 12 * s, 0xFF1C1C1E, 0xFF1C1C1E, 0, .97f);
        Box(f, (float)b.left, (float)b.top, float(b.right - b.left), float(b.bottom - b.top), 12 * s, 0, 0, 0x33FFFFFF, 1);
        for (int i = 0; i < (int)kLayouts.size(); i++) for (int k = 0; k < (int)kLayouts[i].size(); k++) {
            RECT z = local(ZoneIn(Thumb(SnapBar(gSnap.work, s), i, s), kLayouts[i][k], s)); uint32_t c = i == h.lay ? (k == h.zone ? 0xFF0A84FF : 0xFF636366) : 0xFF3A3A3C;
            Box(f, (float)z.left, (float)z.top, float(z.right - z.left), float(z.bottom - z.top), 4 * s, c, c, 0, 1);
        }
    }
}
static bool Snappable(const Pin& p) { return gCfg.snap && !p.Sep() && !p.Flow(); }
// While an app is dragged off the dock: where it would open, shown. p null: over the dock, or not snappable.
static void SnapTrack(const POINT* p) {
    if (!p) { SnapHide(); return; }
    MONITORINFO mi{sizeof mi}; GetMonitorInfoW(MonitorFromPoint(*p, MONITOR_DEFAULTTONEAREST), &mi);
    float s = GetDpiForSystem() / 96.f; for (auto& d : gDocks) if (EqualRect(&d->mon, &mi.rcMonitor)) s = d->s;
    bool same = EqualRect(&gSnap.mon, &mi.rcMonitor);
    SnapHit h = SnapAt(*p, mi.rcMonitor, mi.rcWork, s, same && gSnap.hit.bar);
    if (same && SameHit(h, gSnap.hit) && (h.any || h.bar) == (gSnap.h && IsWindowVisible(gSnap.h))) return;
    gSnap.mon = mi.rcMonitor; gSnap.work = mi.rcWork; gSnap.s = s; gSnap.hit = h;
    if (h.any || h.bar) SnapDraw(); else if (gSnap.h && IsWindowVisible(gSnap.h)) ShowWindow(gSnap.h, SW_HIDE);
}

// ---------------------------------------------------------------- putting the window there
// The window's visible frame fills the zone (its invisible resize borders lie outside it).
static void Place(HWND h, RECT r, bool max) {
    if (IsIconic(h) || IsZoomed(h)) ShowWindow(h, SW_RESTORE);
    RECT wr, fr; GetWindowRect(h, &wr);
    if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &fr, sizeof fr))) { r.left -= fr.left - wr.left; r.top -= fr.top - wr.top; r.right += wr.right - fr.right; r.bottom += wr.bottom - fr.bottom; }
    SetWindowPos(h, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    if (max) ShowWindowAsync(h, SW_MAXIMIZE);   // (moved onto that screen first, so it fills that one)
}
struct Pending { PinP pin; RECT to; bool max; double until, placedAt = 0; HWND placed = nullptr; bool again = false; };
static std::vector<Pending> gPending;   // apps opened by a drop, until their window shows up and is put in place
static void PlacePending() {
    double now = Now();
    for (auto& q : gPending) {
        if (!q.placed || !IsWindow(q.placed))   // its first window (or the real one, once a splash screen has gone)
            for (HWND h : q.pin->wins) if (h != q.placed && IsWindowVisible(h)) { Place(h, q.to, q.max); q.placed = h; q.placedAt = now; q.again = false; break; }
        if (q.placed && !q.again && now - q.placedAt > .6) { if (IsWindow(q.placed)) Place(q.placed, q.to, q.max); q.again = true; }   // apps that put themselves back where they were last time
    }
    gPending.erase(std::remove_if(gPending.begin(), gPending.end(), [&](const Pending& q) { return now > q.until || (q.placed && now - q.placedAt > 6); }), gPending.end());
    if (!gPending.empty()) SetTimer(gCtl, T_SNAP, 250, nullptr);
}
static void OpenIn(const PinP& p, const RECT& to, bool max) {
    p->wins.erase(std::remove_if(p->wins.begin(), p->wins.end(), [](HWND h) { return !IsWindow(h); }), p->wins.end());
    if (!p->wins.empty()) { Place(p->wins[0], to, max); Activate(p->wins[0]); return; }   // open already: that window goes there
    gPending.push_back({p, to, max, Now() + 30}); p->launch = Now(); Launch(*p); SetTimer(gCtl, T_SNAP, 250, nullptr);
}

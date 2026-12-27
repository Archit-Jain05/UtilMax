// DockIt --render and --selftest. Part of dockit.cpp.
#pragma once

// --render out.png [W H mouse scale% [clear]]: the dock for a W x H screen over a plain shade (none with "clear"), the mouse at `mouse` along the edge
static int Render(int argc, wchar_t** argv) {
    auto num = [&](int i, int def) { return argc > i ? _wtoi(argv[i]) : def; };
    LoadPins(); Dock d; d.mon = d.area = {0, 0, num(3, 1920), num(4, 1080)}; d.s = num(6, 100) / 100.f; Fit(d); d.slide = 1;
    for (auto& p : gPins) MakePics(*p, {d.base, d.maxs}, gCfg.shadows, p->pic, p->tint);
    if (num(5, -1) >= 0) {
        d.over = true; d.mag = 1; d.mu = (float)num(5, 0); float x, y; At(d, d.mu, d.off + d.pad + 5, x, y); d.lastHot = d.hot = HitPin(d, {int(x), int(y)});
        d.glow = gCfg.hover == HV_GLOW;
    }
    for (size_t i = 0; i < gPins.size(); i += 5) gPins[i]->wins.push_back(nullptr);   // some as if open
    Img o(d.W, d.H); Surf f{o.w, o.h, o.px.data()}; Paint(d, f, Now()); double t = Now(); for (int i = 0; i < 20; i++) Paint(d, f, Now());
    t = (Now() - t) / 20;
    if (argc <= 7 || wcscmp(argv[7], L"clear")) for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) {
        float k = (x * .7f + y * 2.f) / (o.w * .7f + o.h * 2.f); uint32_t bg = 0xFF000000 | uint32_t(70 + 110 * k) << 16 | uint32_t(96 + 40 * k) << 8 | uint32_t(150 - 30 * k);
        uint32_t& p = o.px[size_t(y) * o.w + x]; Over(bg, p); p = bg;
    }
    printf("icons %d px, magnified %d px, %d pins, strip %dx%d, %.2f ms to draw\n", d.base, d.maxs, (int)gPins.size(), d.W, d.H, t * 1000);
    return SavePng(o, argv[2]) ? 0 : 1;
}

// --icons <folder> <px>: each pin's picture as <n>.png, n its line in pins.tsv (dividers have none), for the settings window
static int Icons(int argc, wchar_t** argv) {
    if (argc < 4) return 2; wstring dir = argv[2]; int px = std::max(16, std::min(256, _wtoi(argv[3]))); CreateDirectoryW(dir.c_str(), nullptr); LoadPins();
    for (size_t i = 0; i < gPins.size(); i++) if (!gPins[i]->Sep()) { Img r = Finish(LoadPic(*gPins[i]), px, false); SavePng(r, (dir + L"\\" + std::to_wstring(i) + L".png").c_str()); }
    return 0;
}

// --render-snap out.png x y: what dragging an app to (x, y) on the main screen shows (over a plain shade)
static int RenderSnap(int argc, wchar_t** argv) {
    if (argc < 5) return 2; MONITORINFO mi{sizeof mi}; GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
    gSnap.mon = mi.rcMonitor; gSnap.work = mi.rcWork; gSnap.s = GetDpiForSystem() / 96.f;
    gSnap.hit = SnapAt({_wtoi(argv[3]), _wtoi(argv[4])}, gSnap.mon, gSnap.work, gSnap.s, true);
    Img o(gSnap.mon.right - gSnap.mon.left, gSnap.mon.bottom - gSnap.mon.top); Surf f{o.w, o.h, o.px.data()}; SnapPaint(f);
    for (auto& p : o.px) { uint32_t bg = 0xFF2B3550; Over(bg, p); p = bg; }
    return SavePng(o, argv[2]) ? 0 : 1;
}

// What Windows hands over when this file or app is dragged.
static IDataObject* Dragged(const wstring& path) {
    static const GUID kData = {0xB8C0BD9F, 0xED24, 0x455C, {0x83, 0xE6, 0xD5, 0x39, 0x0C, 0x4F, 0xE8, 0xC4}};   // BHID_DataObject
    IDataObject* o = nullptr;
    for (int i = 0; i < 20 && !o; i++) {   // (a busy Windows sometimes hands over nothing the first time)
        if (i) Sleep(100);
        IShellItem* it; if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_IShellItem, (void**)&it))) continue;
        it->BindToHandler(nullptr, kData, IID_IDataObject, (void**)&o); it->Release();
    }
    if (!o) { printf("FAIL  Windows gives nothing to drag for %ls\n", path.c_str()); fflush(stdout); ExitProcess(1); }
    return o;
}
static wstring TempFile(const wchar_t* name) { wchar_t t[MAX_PATH]; GetTempPathW(MAX_PATH, t); return wstring(t) + name; }

// --match: every open app window and the pin it belongs to
static int Matches() {
    LoadPins(); std::vector<HWND> v; EnumWindows([](HWND h, LPARAM l) -> BOOL { if (IsAppWindow(h)) ((std::vector<HWND>*)l)->push_back(h); return TRUE; }, (LPARAM)&v);
    for (HWND h : v) {
        Win w = Describe(h); int best = 0, at = -1; for (size_t i = 0; i < gPins.size(); i++) if (!gPins[i]->Sep()) { int m = Match(*gPins[i], w); if (m > best) { best = m; at = (int)i; } }
        std::string s = U8((at < 0 ? wstring(L"(no pin)") : gPins[at]->name) + L"  <-  " + FileName(w.exe) + L"  id=" + w.id + L"\n"); fputs(s.c_str(), stdout);
    }
    return 0;
}

static int SelfTest() {
    int bad = 0; auto ok = [&](const char* n, bool v) { printf("%s  %s\n", v ? "pass" : "FAIL", n); if (!v) bad++; };
    for (auto& c : kCfg) gCfg.*(c.f) = c.def;

    Pin p; p.name = L"Gmail"; p.target = L"C:\\a b\\x.exe"; p.args = L"--q=\"1 2\""; p.icon = L"i,3"; auto q = ParsePin(PinLine(p));
    ok("a pin survives saving", q && q->name == p.name && q->target == p.target && q->args == p.args && q->icon == p.icon && q->dir.empty());
    ok("empty lines aren't pins", !ParsePin(L"") && !ParsePin(L"name only"));

    wstring arg = L"--profile-directory=\"Profile 3\" --app-id=mnhkaebcjjhencmpkapnbdaogjamfbcj";
    ok("Chrome's id for a web app", ChromeAppId(arg) == L"._crx_mnhkaaogjamfbcj.userdata.profile3");
    auto pin = [](const wchar_t* t, const wchar_t* a = L"") { Pin p; p.target = t; p.args = a; return p; };
    auto win = [](const wchar_t* exe, const wchar_t* id = L"") { Win w; w.h = nullptr; w.exe = exe; w.id = id; return w; };
    const wchar_t *cexe = L"c:\\program files\\google\\chrome\\application\\chrome.exe", *mapid = L"chrome._crx_mnhkaaogjamfbcj.userdata.profile3";
    Win chrome = win(cexe, L"chrome"), maps = win(cexe, mapid); Pin pc = pin(L"C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe");
    Pin pm = pin(L"C:\\Program Files\\Google\\Chrome\\Application\\chrome_proxy.exe", arg.c_str()), ps = pin((wstring(L"shell:appsfolder\\") + mapid).c_str());
    ok("a browser window belongs to the browser only", Match(pc, chrome) == 2 && !Match(pm, chrome) && !Match(ps, chrome));
    ok("a web app window belongs to its own pin only", !Match(pc, maps) && Match(pm, maps) == 2 && Match(ps, maps) == 2);
    ok("Discord, started through Update.exe", Match(pin(L"C:\\Users\\a\\AppData\\Local\\Discord\\Update.exe", L"--processStart Discord.exe"), win(L"c:\\users\\a\\appdata\\local\\discord\\app-1.0\\discord.exe")) > 0);
    ok("Steam's window, which is a helper program", Match(pin(L"C:\\Program Files (x86)\\Steam\\Steam.exe"), win(L"c:\\program files (x86)\\steam\\bin\\cef\\steamwebhelper.exe")) == 1);
    ok("programs in Windows' own folder don't mix", !Match(pin(L"C:\\Windows\\System32\\cmd.exe"), win(L"c:\\windows\\system32\\notepad.exe")));

    ok("moving a pin right, left and nowhere", MoveIndex(1, 4) == 3 && MoveIndex(4, 1) == 1 && MoveIndex(2, 2) == 2 && MoveIndex(2, 3) == 2);

    gPins.clear(); for (int i = 0; i < 12; i++) { auto x = std::make_shared<Pin>(); x->target = i == 6 ? L"|" : L"x"; gPins.push_back(x); }
    Dock d; d.mon = d.area = {0, 0, 1920, 1080}; Fit(d); auto r = Layout(d); bool even = true, still = true, inorder = true;
    for (auto& c : r) even = even && std::fabs(c.u - c.rest) < .01f;
    ok("at rest nothing is magnified, and it's centred", even && std::fabs((r.front().u + r.back().u) / 2 - 960) < 1);
    d.mag = 1;
    for (int m = 700; m < 1220; m++) {
        d.mu = (float)m; auto c = Layout(d);
        for (size_t i = 0; i + 1 < c.size(); i++) inorder = inorder && c[i].u < c[i + 1].u;
        for (auto& x : c) if (std::fabs(x.rest - m) < .6f) still = still && std::fabs(x.u - m) < 2.5f;
    }
    ok("the icon under the mouse stays under it", still); ok("icons never swap places", inorder);
    d.mu = r[3].rest; auto c = Layout(d); ok("the one pointed at is the largest", std::fabs(c[3].size - d.maxs) < 1 && c[2].size < c[3].size && c[0].size <= c[2].size);
    d.mag = 0; ok("a drop lands between the right icons", DropSlot(d, r[0].rest - 20) == 0 && DropSlot(d, r[4].rest + 5) == 5 && DropSlot(d, r[11].rest + 30) == 12);
    gDrag = 4; d.slot[4] = d.base + d.gap; ok("a dragged pin's own place counts as one place", DropSlot(d, r[4].rest - 3) == 4 && DropSlot(d, r[3].rest + 5) == 4); gDrag = -1; d.slot[4] = 0;

    bool hit = true; for (int e = 0; e < 4; e++) { gCfg.edge = e; Fit(d); auto k = Layout(d); float x, y; At(d, k[5].u, d.off + d.pad + d.base / 2.f, x, y); hit = hit && HitPin(d, {int(x), int(y)}) == 5; }
    gCfg.edge = 0; ok("clicking finds the icon on all four edges", hit);
    for (int i = 0; i < 60; i++) { auto x = std::make_shared<Pin>(); x->target = L"x"; gPins.push_back(x); }
    Fit(d); ok("too many icons shrink to fit", RestLen(d) + 2 * d.pad <= 1920 && d.base >= 16);

    Img im(37, 37); std::fill(im.px.begin(), im.px.end(), 0xFF336699); bool flat = true;
    for (int n : {16, 90}) for (auto v : Resize(im, n, n).px) flat = flat && v == 0xFF336699;
    ok("resizing keeps colours", flat);

    // dropping, with real drag data
    wstring wdir = Env(L"%WINDIR%"), settings = L"shell:AppsFolder\\windows.immersivecontrolpanel_cw5n1h2txyewy!microsoft.windows.immersivecontrolpanel", lnk = TempFile(L"DockIt test.lnk"), txt = TempFile(L"DockIt test.txt");
    IShellLinkW* l = nullptr; IPersistFile* pf = nullptr; CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&l); l->SetPath((wdir + L"\\notepad.exe").c_str()); l->SetArguments(L"/A \"x y\""); l->QueryInterface(IID_IPersistFile, (void**)&pf); pf->Save(lnk.c_str(), TRUE); pf->Release(); l->Release();
    CloseHandle(CreateFileW(txt.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
    auto one = [](IDataObject* o) { PinP p; if (o) { auto v = PinsFromData(o); if (v.size() == 1) p = v[0]; o->Release(); } return p; };
    PinP a = one(Dragged(wdir + L"\\explorer.exe")), b = one(Dragged(settings)), c2 = one(Dragged(lnk)), dir = one(Dragged(wdir));
    ok("dropping a program", a && Lower(a->target) == Lower(wdir + L"\\explorer.exe") && a->args.empty()); if (!b || Lower(b->target) != Lower(settings)) printf("      got: %ls | %ls\n", b ? b->target.c_str() : L"nothing", b ? b->name.c_str() : L""); ok("dropping a Store app", b && Lower(b->target) == Lower(settings) && !b->name.empty());
    ok("dropping a shortcut pins what it opens", c2 && Lower(c2->target) == Lower(wdir + L"\\notepad.exe") && c2->args == L"/A \"x y\"" && c2->name == L"DockIt test"); ok("dropping a folder", dir && Lower(dir->target) == Lower(wdir));
    bool pics = true; for (auto& x : {a, b, c2, dir}) if (x) { MakePics(*x, {40}, true, x->pic, x->tint); int solid = 0; for (auto v : x->pic[40].px) solid += (v >> 24) > 200; pics = pics && solid > 150; } ok("each of them has an icon", pics);

    gPins.clear(); for (auto t : {L"C:\\one\\one.exe", L"C:\\two\\two.exe", L"shell:AppsFolder\\x!y"}) { auto x = std::make_shared<Pin>(); x->target = t; x->name = t; gPins.push_back(x); }
    gDocks.clear(); gDocks.push_back(std::make_unique<Dock>()); Dock& k = *gDocks[0]; k.mon = k.area = {0, 0, 1920, 1080}; Fit(k); auto cells = Layout(k); POINT o0 = Origin(k); LONG py = 1080 - LONG(k.off + Thick(k) / 2);
    auto at = [&](float u) { return POINTL{o0.x + LONG(u), py}; }; Target* t = new Target(&k); DWORD all = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, e = all;
    IDataObject* o = Dragged(wdir + L"\\explorer.exe"); t->DragEnter(o, 0, at((cells[0].u + cells[1].u) / 2), &e); ok("a program over the dock opens a place for it", k.dropAt == 1 && k.dropOn == -1 && e == DROPEFFECT_LINK);
    e = DROPEFFECT_MOVE; t->DragOver(0, at(cells[1].u), &e); ok("it never moves the original", e == DROPEFFECT_NONE); e = all; t->Drop(o, 0, at((cells[0].u + cells[1].u) / 2), &e); o->Release();
    ok("letting go pins it there", gPins.size() == 4 && Lower(gPins[1]->target) == Lower(wdir + L"\\explorer.exe") && k.dropAt == -1);
    cells = Layout(k); o = Dragged(txt); e = all; t->DragEnter(o, 0, at(cells[0].u), &e); bool on = k.dropOn == 0 && k.dropAt == -1; e = all; t->DragOver(0, at((cells[0].u + cells[1].u) / 2), &e); bool between = k.dropOn == -1 && k.dropAt == 1;
    ok("a document on an icon opens with it, between icons pins it", on && between); gCfg.locked = 1; e = all; t->DragOver(0, at((cells[0].u + cells[1].u) / 2), &e); ok("a locked dock takes nothing", e == DROPEFFECT_NONE && k.dropAt == -1); gCfg.locked = 0; t->DragLeave(); o->Release();
    RECT wa{0, 40, 1920, 1080};
    ok("snapped side by side counts (halves, thirds, bottom quarters); a window just crossing the bottom doesn't",
        Snapped({-7, 40, 967, 1080}, wa) && Snapped({960, 40, 1927, 1080}, wa) && Snapped({640, 40, 1280, 1080}, wa) && Snapped({960, 560, 1920, 1080}, wa)
        && !Snapped({300, 500, 1200, 1100}, wa) && !Snapped({300, 500, 1200, 1080}, wa) && !Snapped({960, 40, 1920, 560}, wa));
    ok("an app filling the screen counts, a window reaching the edge doesn't", Fills({-8, 32, 1928, 1088}, wa) && Fills({0, 40, 1920, 1080}, wa) && !Fills({100, 300, 1200, 1080}, wa) && !Fills({0, 40, 960, 1080}, wa));
    {   // Fill the width: the bar's ends land on the margins (24 px in from the sides at 125 %)
        Cfg was = gCfg; gCfg.stretch = 1; gCfg.margin = 19; gCfg.edge = E_BOTTOM; Dock w; w.mon = w.area = {0, 0, 1920, 1080}; w.s = 1.25f; Fit(w);
        float from, to; Layout(w, &from, &to); float a0 = from - w.pad + w.gap / 2, a1 = to + w.pad - w.gap / 2; gCfg = was;
        ok("Fill the width: from margin to margin", std::fabs(a0 - 24) < 1 && std::fabs(a1 - 1896) < 1);
    }
    {   // a workflow runs its steps in order: a command, then a wait
        wstring f = TempFile(L"dockit-wf.tsv"), out = TempFile(L"dockit-wf.txt"); DeleteFileW(out.c_str());
        std::string s = U8(L"run\techo ok> \"" + out + L"\"\nwait\t0.1\n"); HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); DWORD n; WriteFile(h, s.data(), (DWORD)s.size(), &n, nullptr); CloseHandle(h);
        double t = Now(); RunWorkflow(f); bool ran = GetFileAttributesW(out.c_str()) != INVALID_FILE_ATTRIBUTES, waited = Now() - t >= .09; DeleteFileW(f.c_str()); DeleteFileW(out.c_str());
        Pin w; w.target = L"workflow:x"; Win any{}; ok("workflow: runs its steps, has no windows", ran && waited && w.Flow() && !Match(w, any));
    }
    {   // dropping on a screen edge: halves at the sides, quarters in the corners, the layouts bar at the top
        RECT mon{0, 0, 1920, 1080}, work{0, 40, 1920, 1080}; float s = 1.25f;
        SnapHit l = SnapAt({1, 500}, mon, work, s, false), r = SnapAt({1918, 500}, mon, work, s, false), q = SnapAt({1, 1078}, mon, work, s, false);
        SnapHit top = SnapAt({960, 1}, mon, work, s, false), mid = SnapAt({960, 500}, mon, work, s, false);
        RECT z = ZoneIn(Thumb(SnapBar(work, s), 4, s), kLayouts[4][1], s); SnapHit on = SnapAt({(z.left + z.right) / 2, (z.top + z.bottom) / 2}, mon, work, s, true);
        RECT L{0, 40, 960, 1080}, R{960, 40, 1920, 1080}, BL{0, 560, 960, 1080}, TR{960, 40, 1920, 560};
        ok("snap: edges, corners, the top and its layouts", l.any && EqualRect(&l.to, &L) && EqualRect(&r.to, &R) && EqualRect(&q.to, &BL) && top.bar && top.max && EqualRect(&top.to, &work)
            && !mid.any && !mid.bar && on.any && on.lay == 4 && on.zone == 1 && EqualRect(&on.to, &TR));
        // and a window put there fills it (a hidden one, so nothing shows on screen)
        HWND w = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_OVERLAPPEDWINDOW, 300, 300, 400, 300, nullptr, nullptr, nullptr, nullptr);
        RECT want{100, 140, 1060, 1080}, got; Place(w, want, false); GetWindowRect(w, &got); RECT fr = got; DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &fr, sizeof fr); DestroyWindow(w);
        ok("snap: a window put in a zone fills it", EqualRect(&fr, &want) || EqualRect(&got, &want));
    }
    // auto-hide: a dock that is up stays up while the mouse rests between it and the screen edge
    ok("the strip along the edge keeps it up", InBand(k, {960, 1079}) && InBand(k, {5, 1079}) && !InBand(k, {960, 1060}) && !InBand(k, {960, 200}));
    gCfg.hide = H_AUTO; k.want = false; k.over = false; k.hold = 0; Evaluate(k); bool down = !k.want; k.hold = Now() + 5; Evaluate(k); bool up = k.want; k.hold = 0; k.want = false; Evaluate(k);
    ok("auto-hide: down until asked for, then up", down && up && !k.want); gCfg.hide = H_DODGE;
    Remove(1); bool gone = gPins.size() == 3 && gGone; Undo(); ok("unpin and undo", gone && gPins.size() == 4 && Lower(gPins[1]->target) == Lower(wdir + L"\\explorer.exe") && !gGone);
    t->Release(); gDocks.clear(); DeleteFileW(lnk.c_str()); DeleteFileW(txt.c_str());
    printf("%s\n", bad ? "SOME FAILED" : "all passed"); return bad;
}

// Drawing shared by UtilMax's own utilities: pictures, rounded boxes, discs and text, straight into memory.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#define NTDDI_VERSION 0x0A000006
#include <windows.h>
#include <windowsx.h>
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
using std::wstring;

static double Now() {
    static LARGE_INTEGER f = [] { LARGE_INTEGER q; QueryPerformanceFrequency(&q); return q; }();
    LARGE_INTEGER c; QueryPerformanceCounter(&c); return double(c.QuadPart) / f.QuadPart;
}

// ================================================================ pictures (premultiplied BGRA)
struct Img { int w = 0, h = 0; std::vector<uint32_t> px; Img() {} Img(int W, int H) : w(W), h(H), px(size_t(W) * H) {} };
struct Surf { int w, h; uint32_t* px; };

static inline uint32_t Mul(uint32_t c, uint32_t a) {   // a 0..256
    return ((c & 0xFF00FF) * a >> 8 & 0xFF00FF) | ((c >> 8 & 0xFF00FF) * a & 0xFF00FF00);
}
static inline void Over(uint32_t& d, uint32_t s) {
    uint32_t a = s >> 24;
    if (a == 255) d = s; else if (a) d = s + Mul(d, 256 - a - (a >> 7));
}
static inline uint32_t Pre(uint32_t argb, float k = 1) {
    float a = (argb >> 24) / 255.f * k;
    return uint32_t(a * 255 + .5f) << 24 | uint32_t((argb >> 16 & 255) * a + .5f) << 16 | uint32_t((argb >> 8 & 255) * a + .5f) << 8 | uint32_t((argb & 255) * a + .5f);
}

// Resize with a triangle filter as wide as the shrink factor: clean at any size.
static Img Resize(const Img& s, int W, int H) {
    if (s.w == W && s.h == H) return s;
    struct Span { int from; std::vector<float> k; };
    auto spans = [](int in, int out) {
        std::vector<Span> v(out); float r = float(in) / out, wd = std::max(1.f, r);
        for (int i = 0; i < out; i++) {
            float c = (i + .5f) * r - .5f; int a = std::max(0, (int)std::ceil(c - wd)), b = std::min(in - 1, (int)std::floor(c + wd));
            v[i].from = a; float sum = 0;
            for (int j = a; j <= b; j++) { float k = std::max(0.f, 1 - std::fabs(j - c) / wd); v[i].k.push_back(k); sum += k; }
            for (auto& k : v[i].k) k /= sum;
        }
        return v;
    };
    auto sx = spans(s.w, W), sy = spans(s.h, H);
    std::vector<float> t(size_t(W) * s.h * 4);
    for (int y = 0; y < s.h; y++) for (int x = 0; x < W; x++) {
        float c[4] = {};
        for (size_t j = 0; j < sx[x].k.size(); j++) { uint32_t p = s.px[size_t(y) * s.w + sx[x].from + j]; float k = sx[x].k[j]; for (int q = 0; q < 4; q++) c[q] += k * (p >> (q * 8) & 255); }
        memcpy(&t[(size_t(y) * W + x) * 4], c, sizeof c);
    }
    Img o(W, H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        float c[4] = {};
        for (size_t j = 0; j < sy[y].k.size(); j++) { float* p = &t[((sy[y].from + j) * W + x) * 4]; float k = sy[y].k[j]; for (int q = 0; q < 4; q++) c[q] += k * p[q]; }
        uint32_t v = 0; for (int q = 0; q < 4; q++) v |= uint32_t(std::min(255.f, c[q] + .5f)) << (q * 8);
        o.px[size_t(y) * W + x] = v;
    }
    return o;
}

static const float MARGIN = .16f;   // around every icon, for its shadow
// The icon at `size` px on a canvas with room for a soft shadow, which is drawn in.
static Img Finish(const Img& src, int size, bool shadow) {
    Img i = Resize(src, size, size);
    int m = (int)std::ceil(size * MARGIN), n = size + 2 * m;
    Img o(n, n);
    if (shadow) {
        std::vector<float> a(size_t(n) * n), b(a.size());
        int dy = std::max(1, int(size * .05f + .5f)), r = std::max(1, int(size * .045f + .5f));
        for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) if (y + m + dy < n) a[size_t(y + m + dy) * n + x + m] = float(i.px[size_t(y) * size + x] >> 24);
        auto blur = [&](std::vector<float>& s, std::vector<float>& d, int st, int ln) {
            for (int l = 0; l < n; l++) { float sum = 0; auto at = [&](int k) -> float { return k < 0 || k >= n ? 0 : s[size_t(l) * ln + size_t(k) * st]; };
                for (int k = -r; k <= r; k++) sum += at(k);
                for (int k = 0; k < n; k++) { d[size_t(l) * ln + size_t(k) * st] = sum / (2 * r + 1); sum += at(k + r + 1) - at(k - r); } }
        };
        blur(a, b, 1, n); blur(b, a, n, 1); blur(a, b, 1, n); blur(b, a, n, 1);
        for (size_t k = 0; k < a.size(); k++) o.px[k] = uint32_t(a[k] * .42f) << 24;
    }
    for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) Over(o.px[size_t(y + m) * n + x + m], i.px[size_t(y) * size + x]);
    return o;
}

// Draws s into the box, stretched (bilinear), faded by a.
static void Draw(Surf& d, const Img& s, float x, float y, float w, float h, float a = 1) {
    if (!s.w || w < 1 || h < 1 || a <= 0) return;
    int x0 = std::max(0, (int)std::floor(x)), y0 = std::max(0, (int)std::floor(y)), x1 = std::min(d.w, (int)std::ceil(x + w)), y1 = std::min(d.h, (int)std::ceil(y + h));
    uint32_t A = uint32_t(std::min(1.f, a) * 256);
    if (std::fabs(w - s.w) < .01f && std::fabs(h - s.h) < .01f && std::fabs(x - std::round(x)) < .01f && std::fabs(y - std::round(y)) < .01f) {
        int ox = (int)std::round(x), oy = (int)std::round(y);
        for (int j = std::max(0, oy); j < std::min(d.h, oy + s.h); j++) for (int i = std::max(0, ox); i < std::min(d.w, ox + s.w); i++) {
            uint32_t p = s.px[size_t(j - oy) * s.w + i - ox]; if (p) Over(d.px[size_t(j) * d.w + i], A == 256 ? p : Mul(p, A)); }
        return;
    }
    float kx = s.w / w, ky = s.h / h;
    for (int j = y0; j < y1; j++) {
        float v = (j + .5f - y) * ky - .5f; int vi = (int)std::floor(v); uint32_t fv = uint32_t((v - vi) * 256);
        for (int i = x0; i < x1; i++) {
            float u = (i + .5f - x) * kx - .5f; int ui = (int)std::floor(u); uint32_t fu = uint32_t((u - ui) * 256);
            auto at = [&](int X, int Y) -> uint32_t { return X < 0 || Y < 0 || X >= s.w || Y >= s.h ? 0 : s.px[size_t(Y) * s.w + X]; };
            uint32_t t = Mul(at(ui, vi), 256 - fu) + Mul(at(ui + 1, vi), fu), b = Mul(at(ui, vi + 1), 256 - fu) + Mul(at(ui + 1, vi + 1), fu);
            uint32_t p = Mul(t, 256 - fv) + Mul(b, fv);
            if (A != 256) p = Mul(p, A);
            if (p) Over(d.px[size_t(j) * d.w + i], p);
        }
    }
}

// A rounded box, shaded top to bottom, with a 1 px border inside its edge.
static void Box(Surf& d, float x, float y, float w, float h, float r, uint32_t top, uint32_t bottom, uint32_t border, float a = 1) {
    r = std::min(r, std::min(w, h) / 2);
    int x0 = std::max(0, (int)x), y0 = std::max(0, (int)y), x1 = std::min(d.w, (int)std::ceil(x + w)), y1 = std::min(d.h, (int)std::ceil(y + h));
    for (int j = y0; j < y1; j++) {
        float t = std::min(1.f, std::max(0.f, (j + .5f - y) / h)); uint32_t c = 0;
        for (int q = 0; q < 32; q += 8) c |= uint32_t((top >> q & 255) * (1 - t) + (bottom >> q & 255) * t + .5f) << q;
        uint32_t fill = Pre(c, a), line = Pre(border, a);
        float cy = std::fabs(j + .5f - (y + h / 2)) - (h / 2 - r);
        for (int i = x0; i < x1; i++) {
            float cx = std::fabs(i + .5f - (x + w / 2)) - (w / 2 - r);
            float dist = std::min(std::max(cx, cy), 0.f) + std::hypot(std::max(cx, 0.f), std::max(cy, 0.f)) - r;   // < 0 inside
            float cov = std::min(1.f, std::max(0.f, .5f - dist)); if (cov <= 0) continue;
            uint32_t& p = d.px[size_t(j) * d.w + i];
            Over(p, cov >= 1 ? fill : Mul(fill, uint32_t(cov * 256)));
            float edge = std::min(cov, std::max(0.f, dist + 1.5f)); if (edge > 0 && line) Over(p, Mul(line, uint32_t(std::min(1.f, edge) * 256)));
        }
    }
}
static void Disc(Surf& d, float cx, float cy, float r, uint32_t argb, float a, float soft = 1) {   // soft: width of the fading edge
    for (int j = std::max(0, int(cy - r - 1)); j < std::min(d.h, int(cy + r + 2)); j++) for (int i = std::max(0, int(cx - r - 1)); i < std::min(d.w, int(cx + r + 2)); i++) {
        float k = (r - std::hypot(i + .5f - cx, j + .5f - cy)) / soft + (soft > 2 ? 0 : .5f); if (k <= 0) continue;   // a soft one has faded out at r
        k = std::min(1.f, k); if (soft > 2) k = k * k * (3 - 2 * k);
        Over(d.px[size_t(j) * d.w + i], Pre(argb, a * k));
    }
}

// heavy: a little thicker than regular, for small labels. The outline is traced as well as filled: a real semibold isn't
// always there (with Segoe UI swapped for SF Pro, "Segoe UI Semibold" turns out italic).
static Img Text(const wstring& s, float px, uint32_t argb, int maxw, bool heavy = false) {
    using namespace Gdiplus;
    FontFamily fam(L"Segoe UI"); Font f(&fam, px, FontStyleRegular, UnitPixel); StringFormat sf(StringFormat::GenericTypographic());
    sf.SetFormatFlags(StringFormatFlagsNoWrap); sf.SetTrimming(StringTrimmingEllipsisCharacter);
    Bitmap one(1, 1, PixelFormat32bppPARGB); Graphics g1(&one); RectF b; g1.MeasureString(s.c_str(), -1, &f, RectF(0, 0, (REAL)maxw, 200), &sf, &b);
    Img o(std::max(1, (int)std::ceil(b.Width) + 2), std::max(1, (int)std::ceil(b.Height)));
    Bitmap bm(o.w, o.h, o.w * 4, PixelFormat32bppPARGB, (BYTE*)o.px.data()); Graphics g(&bm);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias); SolidBrush br((Color(argb)));
    if (heavy) {
        GraphicsPath path; path.AddString(s.c_str(), -1, &fam, FontStyleRegular, px, RectF(0, 0, (REAL)o.w, (REAL)o.h), &sf);
        Pen pen(Color(argb), px * .05f); pen.SetLineJoin(LineJoinRound); g.SetSmoothingMode(SmoothingModeAntiAlias); g.FillPath(&br, &path); g.DrawPath(&pen, &path);
    } else g.DrawString(s.c_str(), -1, &f, RectF(0, 0, (REAL)o.w, (REAL)o.h), &sf, &br);
    return o;
}

static bool SavePng(Img& i, const wchar_t* file) {   // (pixels are kept premultiplied; a PNG wants them plain)
    Img u = i; for (auto& p : u.px) { uint32_t a = p >> 24; if (a && a < 255) p = a << 24 | std::min(255u, (p >> 16 & 255) * 255 / a) << 16 | std::min(255u, (p >> 8 & 255) * 255 / a) << 8 | std::min(255u, (p & 255) * 255 / a); }
    Gdiplus::Bitmap b(u.w, u.h, u.w * 4, PixelFormat32bppARGB, (BYTE*)u.px.data());
    CLSID png{0x557CF406, 0x1A04, 0x11D3, {0x9A, 0x73, 0x00, 0x00, 0xF8, 0x1E, 0xF3, 0x2E}}; return b.Save(file, &png, nullptr) == Gdiplus::Ok;
}

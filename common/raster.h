// raster.h - an integer anti-aliased rasteriser for an OP-XY panel on the OP-1 Field's page.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Max Mockett
//
// The MPC port's raster.h (MPC-Nexus src/screen/raster.h) without floating point, which an open-field pack cannot
// link. Outlines in 1/256 px are filled by the nonzero rule on four sub-rows a pixel: each edge drops its crossing
// of each sub-row into that sub-row's list as it is added; a pass then sorts each list, walks it with the winding,
// and adds each span's exact horizontal cover into the row's coverage. Outlines wound the same way in one pass
// (a stroke's segments, a fill and its rim) make one shape where they overlap.
//
// Depth, as on the MPC: the still city is drawn once into a cache, and each pixel keeps the drawing order of the
// last still outline covering at least half of it. A node drawn later paints a pixel only where its own order is
// later than that: so the train passes behind the nearer towers and the fog lies only over the far city.
//
// Pixels are RGB565 (the unit's own). No division in a pass but one an edge; no allocation (the buffers are the
// pack's working memory, handed in).
#pragma once

namespace field_screen {

typedef int i32;
typedef unsigned u32;
typedef unsigned short u16;

const int W = 480, H = 224;
const int SUB = 4;                          // sub-rows a pixel
const int CROSS = 60;                       // crossings a sub-row holds
const int ONE = 256;                        // 1 px in the rasteriser's units

struct Point { i32 x, y; };                 // 1/256 px

inline u16 rgb565(u32 rgb) {
    return static_cast<u16>(((rgb >> 8) & 0xF800u) | ((rgb >> 5) & 0x07E0u) | ((rgb >> 3) & 0x001Fu));
}
// a + (b - a) x t / 256 on each channel of two 0xRRGGBB colours
inline u32 mix(u32 a, u32 b, i32 t) {
    u32 out = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        const i32 x = static_cast<i32>((a >> shift) & 255), y = static_cast<i32>((b >> shift) & 255);
        out |= static_cast<u32>(x + (((y - x) * t) >> 8)) << shift;
    }
    return out;
}

// What the rasteriser works in: its own buffers, from the pack's working memory.
struct RasterMemory {
    i32 cross[H * SUB][CROSS];              // each sub-row's crossings: x (1/256 px) x 2, the low bit the winding's way
    u16 count[H * SUB];
    i32 cover[W + 2];                       // a row's coverage, 0..256 a pixel
};

class Raster {
public:
    void target(u16* pixels, u16* depth, RasterMemory* m) { px_ = pixels; depth_ = depth; m_ = m; unclip(); }

    // Painting is held to this rectangle (px), the whole page unless set.
    void clip(int x0, int y0, int x1, int y1) { cx0_ = x0; cy0_ = y0; cx1_ = x1; cy1_ = y1; }
    void unclip() { cx0_ = 0; cy0_ = 0; cx1_ = W; cy1_ = H; }

    void begin() {
        x0_ = y0_ = 0x7fffffff;
        x1_ = y1_ = -0x7fffffff;
        any_ = false;
    }
    void polygon(const Point* p, int n) {
        for (int j = 0; j < n; ++j) edge(p[j], p[j + 1 < n ? j + 1 : 0]);
    }
    // A closed outline stroked `width` (1/256 px) wide: each side a box with square ends, all wound one way.
    // reversed winds them the other way, to share a pass with a fill wound that way.
    void outline(const Point* p, int n, i32 width, bool reversed = false) {
        const i32 hw = width >> 1;
        for (int j = 0; j < n; ++j) {
            const Point a = p[j], b = p[j + 1 < n ? j + 1 : 0];
            const i32 dx = b.x - a.x, dy = b.y - a.y;
            const i32 len = length(dx, dy);
            if (len < 1) continue;
            const i32 ux = dx * hw / len, uy = dy * hw / len;   // along the side, half a width
            const Point q[4] = {{a.x - uy - ux, a.y + ux - uy}, {b.x - uy + ux, b.y + ux + uy},
                                {b.x + uy + ux, b.y - ux + uy}, {a.x + uy - ux, a.y - ux - uy}};
            if (reversed) {
                const Point r[4] = {q[3], q[2], q[1], q[0]};
                polygon(r, 4);
            } else {
                polygon(q, 4);
            }
        }
    }
    // An outline's signed area's sign (the shoelace sum, x down y): > 0, 0 or < 0.
    static int area_sign(const Point* p, int n) {
        i32 sum = 0;
        for (int j = 0; j < n; ++j) {
            const Point a = p[j], b = p[j + 1 < n ? j + 1 : 0];
            sum += ((a.x >> 4) * (b.y >> 4) - (b.x >> 4) * (a.y >> 4)) >> 4;
        }
        return sum > 0 ? 1 : sum < 0 ? -1 : 0;
    }

    // Paints the pass: colour 0xRRGGBB at opacity alpha (0..256), as drawing order `order`. still: a still outline,
    // which sets the depth where it covers half a pixel or more; otherwise a node, painted only where no later
    // still outline lies.
    void paint(u32 rgb, int alpha, u16 order, bool still) {
        if (!any_) return;
        int by = y0_ < 0 ? 0 : y0_ >> 8;
        int ey = (y1_ + ONE - 1) >> 8;
        if (ey > H) ey = H;
        int bx = x0_ < 0 ? 0 : x0_ >> 8;
        int ex = (x1_ >> 8) + 1;
        if (ex > W) ex = W;
        if (bx < cx0_) bx = cx0_;
        if (ex > cx1_) ex = cx1_;
        if (by < cy0_) by = cy0_;
        if (ey > cy1_) ey = cy1_;
        if (alpha <= 0 || ex <= bx || ey <= by || x1_ < 0 || y1_ < 0) { clear(by, ey); return; }
        const int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
        i32* cover = m_->cover;
        for (int x = bx; x <= ex; ++x) cover[x] = 0;
        for (int y = by; y < ey; ++y) {
            int touched = 0;
            for (int s = 0; s < SUB; ++s) touched |= row(y * SUB + s, bx, ex);
            if (!touched) continue;
            u16* out = px_ + y * W;
            u16* d = depth_ + y * W;
            for (int x = bx; x < ex; ++x) {
                i32 c = cover[x];
                cover[x] = 0;
                if (c <= 0) continue;
                if (c > 256) c = 256;
                c = (c * alpha) >> 8;
                if (c <= 0) continue;
                if (still) {
                    if (c >= 128) d[x] = order;
                } else if (d[x] > order) {
                    continue;
                }
                const u16 o = out[x];
                const int orr = (o >> 8) & 0xF8, og = (o >> 3) & 0xFC, ob = (o << 3) & 0xF8;
                const int nr = orr + (((r - orr) * c) >> 8), ng = og + (((g - og) * c) >> 8), nb = ob + (((b - ob) * c) >> 8);
                out[x] = static_cast<u16>(((nr & 0xF8) << 8) | ((ng & 0xFC) << 3) | (nb >> 3));
            }
        }
        clear(0, 0);
    }

    // The pass's coverage, as a node drawn now would paint it (held where a later still outline lies), into `mask`:
    // a byte a pixel (0..255) over the pass's box, which is answered in *x, *y, *w, *h. False (and nothing kept) when
    // the box holds more than `room` pixels or touches nothing.
    bool capture(unsigned char* mask, u32 room, u16 order, int* mx, int* my, int* mw, int* mh) {
        if (!any_) return false;
        int by = y0_ < 0 ? 0 : y0_ >> 8;
        int ey = (y1_ + ONE - 1) >> 8;
        if (ey > H) ey = H;
        int bx = x0_ < 0 ? 0 : x0_ >> 8;
        int ex = (x1_ >> 8) + 1;
        if (ex > W) ex = W;
        if (by < cy0_) by = cy0_;
        if (ey > cy1_) ey = cy1_;
        if (bx < cx0_) bx = cx0_;
        if (ex > cx1_) ex = cx1_;
        const int w = ex - bx, h = ey - by;
        if (w <= 0 || h <= 0 || static_cast<u32>(w * h) > room || x1_ < 0 || y1_ < 0) { clear(0, 0); return false; }
        for (int k = 0; k < w * h; ++k) mask[k] = 0;
        i32* cover = m_->cover;
        for (int x = bx; x <= ex; ++x) cover[x] = 0;
        for (int y = by; y < ey; ++y) {
            int touched = 0;
            for (int s = 0; s < SUB; ++s) touched |= row(y * SUB + s, bx, ex);
            if (!touched) continue;
            const u16* d = depth_ + y * W;
            unsigned char* out = mask + (y - by) * w - bx;
            for (int x = bx; x < ex; ++x) {
                i32 c = cover[x];
                cover[x] = 0;
                if (c <= 0 || d[x] > order) continue;
                out[x] = static_cast<unsigned char>(c > 255 ? 255 : c);
            }
        }
        clear(0, 0);
        *mx = bx; *my = by; *mw = w; *mh = h;
        return true;
    }
    // A kept mask painted into the pixels in colour rgb at opacity alpha (0..256), within the clip.
    void blend_mask(const unsigned char* mask, int mx, int my, int mw, int mh, u32 rgb, int alpha) {
        int x0 = mx > cx0_ ? mx : cx0_, x1 = mx + mw < cx1_ ? mx + mw : cx1_;
        int y0 = my > cy0_ ? my : cy0_, y1 = my + mh < cy1_ ? my + mh : cy1_;
        if (x1 <= x0 || y1 <= y0 || alpha <= 0) return;
        const int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
        for (int y = y0; y < y1; ++y) {
            const unsigned char* m = mask + (y - my) * mw - mx;
            u16* out = px_ + y * W;
            for (int x = x0; x < x1; ++x) {
                int c = m[x];
                if (!c) continue;
                c = ((c == 255 ? 256 : c) * alpha) >> 8;     // 255 is kept for full cover
                const u16 o = out[x];
                const int orr = (o >> 8) & 0xF8, og = (o >> 3) & 0xFC, ob = (o << 3) & 0xF8;
                const int nr = orr + (((r - orr) * c) >> 8), ng = og + (((g - og) * c) >> 8), nb = ob + (((b - ob) * c) >> 8);
                out[x] = static_cast<u16>(((nr & 0xF8) << 8) | ((ng & 0xFC) << 3) | (nb >> 3));
            }
        }
    }

private:
    // |(dx, dy)| in the same units, to within a part in a thousand: an octagonal estimate refined by one Newton step.
    static i32 length(i32 dx, i32 dy) {
        i32 a = dx < 0 ? -dx : dx, b = dy < 0 ? -dy : dy;
        if (a < b) { const i32 t = a; a = b; b = t; }
        if (!a) return 0;
        i32 g = a + ((b * 3) >> 3);                         // within 7%
        const i32 sa = a >> 6, sb = b >> 6;                // scaled so the squares stay in 31 bits (a < 2^21)
        if (sa > 0) {
            const i32 sg = g >> 6;
            if (sg > 0) g = ((sg + (sa * sa + sb * sb) / sg) >> 1) << 6;
        } else {
            g = (g + (a * a + b * b) / g) >> 1;
        }
        return g;
    }

    void edge(Point a, Point b) {
        if (a.y == b.y) return;
        if (a.x < x0_) x0_ = a.x;
        if (b.x < x0_) x0_ = b.x;
        if (a.x > x1_) x1_ = a.x;
        if (b.x > x1_) x1_ = b.x;
        if (a.y < y0_) y0_ = a.y;
        if (b.y < y0_) y0_ = b.y;
        if (a.y > y1_) y1_ = a.y;
        if (b.y > y1_) y1_ = b.y;
        int way = 1;
        if (a.y > b.y) { const Point t = a; a = b; b = t; way = 0; }
        // the sub-rows whose centres it crosses: centre of sub-row s at (s + 1/2) x 64 in 1/256 px
        int s0 = (a.y - 32 + 63) >> 6;                      // the first centre at or below a.y
        int s1 = (b.y - 32 + 63) >> 6;                      // the first at or below b.y: not crossed
        if (s0 < cy0_ * SUB) s0 = cy0_ * SUB;               // only the rows the clip lets be painted
        if (s1 > cy1_ * SUB) s1 = cy1_ * SUB;
        if (s0 >= s1) return;
        const i32 dx = b.x - a.x, dy = b.y - a.y;
        // x at a sub-row: a.x + (centre - a.y) x dx / dy; dx x 256 / dy keeps 8 more bits (|dx| < 2^21)
        const i32 step = static_cast<i32>((dx << 7) / dy);  // 1/128 of a unit of x per unit of y
        for (int s = s0; s < s1; ++s) {
            const i32 cy = s * 64 + 32;
            const i32 x = a.x + (((cy - a.y) * step) >> 7);
            const int n = m_->count[s];
            if (n >= CROSS) continue;
            m_->cross[s][n] = (x << 1) | way;
            m_->count[s] = static_cast<u16>(n + 1);
        }
        any_ = true;
    }

    // One sub-row's spans into the row's coverage; 1 when it had any. Empties its list.
    int row(int s, int bx, int ex) {
        const int n = m_->count[s];
        if (!n) return 0;
        i32* c = m_->cross[s];
        for (int i = 1; i < n; ++i) {                       // a few crossings: insertion sort by x
            const i32 v = c[i];
            int j = i - 1;
            while (j >= 0 && (c[j] >> 1) > (v >> 1)) { c[j + 1] = c[j]; --j; }
            c[j + 1] = v;
        }
        m_->count[s] = 0;
        i32* cover = m_->cover;
        const i32 left = bx << 8, right = ex << 8;
        int wind = 0, start = 0;
        for (int i = 0; i < n; ++i) {
            const int was = wind;
            wind += (c[i] & 1) ? 1 : -1;
            const i32 x = c[i] >> 1;
            if (!was && wind) start = x;
            else if (was && !wind) span(cover, start < left ? left : start, x > right ? right : x);
        }
        return 1;
    }
    // A span of a sub-row, [a, b) in 1/256 px: a quarter of each pixel's cover by the share of it the span holds.
    static void span(i32* cover, i32 a, i32 b) {
        if (b <= a) return;
        const int ia = a >> 8, ib = b >> 8;
        if (ia == ib) { cover[ia] += (b - a) >> 2; return; }
        cover[ia] += (256 - (a & 255)) >> 2;
        for (int x = ia + 1; x < ib; ++x) cover[x] += 64;
        cover[ib] += (b & 255) >> 2;
    }
    void clear(int by, int ey) {
        if (!any_) return;
        int s0 = (y0_ >> 6) - 1, s1 = (y1_ >> 6) + 2;
        if (s0 < cy0_ * SUB) s0 = cy0_ * SUB;               // edge() filled no row outside the clip
        if (s1 > cy1_ * SUB) s1 = cy1_ * SUB;
        for (int s = s0; s < s1; ++s) m_->count[s] = 0;
        (void)by; (void)ey;
    }

    // no initialisers: a pack runs no constructors; zeroed as static data
    u16* px_;
    u16* depth_;
    RasterMemory* m_;
    i32 x0_, y0_, x1_, y1_;
    bool any_;
    int cx0_, cy0_, cx1_, cy1_;
};

}  // namespace field_screen

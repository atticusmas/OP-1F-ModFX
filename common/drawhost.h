// drawhost.h - an OP-XY machine's own screen code, drawn in colour on the OP-1 Field's page.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Max Mockett
//
// An OP-XY machine draws its screen by filling an opxy::draw::Frame each frame (its display.cpp, unchanged): where
// each node of its panel artwork stands, how it is scaled and turned, which palette swatch paints it, the reshaping
// paths' points and the text slots. The OP-XY's renderer then draws the artwork so. This draws the same frame on the
// OP-1 Field's 480 x 224 page: the panel's 480 x 220 at the page's foot (4 px down), its header's 38 px under a
// legend band of the pack's own, every grey turned to a colour by the effect's Spec, and the parts the knobs turn now
// tinted in the knobs' colours.
//
// Cost, as Nexus's page: the still artwork is drawn once into a cache with each pixel's depth; a frame compares each
// node with the last, and draws again only the rectangles that changed, over the cache, the nodes in order and held
// below any nearer still artwork. The pack blits only those rectangles to a held page.
//
// Spec, a struct of statics the effect's pack gives:
//   art                namespace alias: items, xy, palette, texts (tools/make_art.py)
//   skip(node)         true for the OP-XY header's nodes, which the legend band replaces
//   colour(node, item, grey, stroke)   0xRRGGBB for an outline's grey (node -1 for still artwork)
//   controls(node)     the controls (0..15) that move a node, two at most (16 for none), for the knobs' tints
#pragma once

#include "raster.h"
#include <opxy/draw.hpp>

namespace field_screen {

const int BAND = 40;                                       // the legend's rows
const int OY = H - 220;                                    // the OP-XY's screen, 4 px down
const u32 BAND_COLOUR = 0x05070D;
const u32 KNOB_TINT[4] = {0x4A7FC4, 0xD8A54A, 0xC4C8CC, 0xF06A28};   // blue, gold, grey, orange
const u32 KNOB_INK[4] = {0x6E9CD8, 0xE8B85C, 0xD0D3D6, 0xFF7A36};

struct HostMemory {
    u16 frame[W * H];
    u16 cache[W * H];
    u16 depth[W * H];
    RasterMemory raster;
};

// The legend's state: the first of the four live controls (0, 4, 8 or 12), the one just turned and how long ago.
struct Legend { u32 base; int turned; i32 turned_age; };
struct Controls { unsigned char a, b; };
struct Rect { short x0, y0, x1, y1; };

template <class Spec, class Fr>
class DrawHost {
public:
    static const int RECTS = 24;
    static const u32 ITEMS = Spec::art_items, NODES = Fr::node_count;

    void attach(HostMemory* m) {
        m_ = m;
        raster_.target(m_->cache, m_->depth, &m_->raster);
        built_ = 0;
    }
    bool ready() const { return m_ && built_ > ITEMS; }

    // Draws more of the still artwork: up to `outlines` items a call. True once all is drawn.
    bool build(u32 outlines) {
        if (!m_) return false;
        if (!built_) {
            const u16 c = rgb565(Spec::background);
            for (int k = 0; k < W * H; ++k) { m_->cache[k] = c; m_->depth[k] = 0; }
            built_ = 1;
        }
        while (built_ <= ITEMS && outlines) {
            const u32 i = built_ - 1;
            if (i < ITEMS && Spec::items[i].node < 0) {
                Point* pts = pts_;               // the points live with the host: the display thread's stack is small
                const int n = still_points(i, pts);
                raster_.unclip();
                raster_.clip(0, BAND, W, H);
                paint_item(i, pts, n, -1, 0, 1024, true);
                --outlines;
            }
            ++built_;
        }
        if (ready() && !banded_) {
            const u16 c = rgb565(BAND_COLOUR);
            for (int k = 0; k < W * BAND; ++k) { m_->cache[k] = c; m_->depth[k] = 0xFFFF; }
            banded_ = 1;
        }
        return ready();
    }

    // One frame into m->frame from the machine's frame: only what changed, unless `full`. Answers the rectangles drawn.
    int frame(const Fr& f, const Legend& legend, bool full, Rect* drawn) {
        rects_ = 0;
        if (full) add({0, 0, W, H});
        for (u32 k = 0; k < NODES; ++k) {
            Shot s;
            shoot(f, k, legend, &s);
            changed_[k] = full || !same(s, shot_[k]);
            shot_[k] = s;
        }
        Point* pts = pts_;
        for (u32 i = 0; i < ITEMS; ++i) {
            const int node = Spec::items[i].node;
            if (node < 0 || !changed_[node]) continue;
            if (box_[i].x1 > box_[i].x0) add(box_[i]);
            box_[i].x0 = box_[i].x1 = 0;
            if (!shot_[node].shown) continue;
            const int n = node_points(f, i, pts);
            box_[i] = bound(pts, n, shot_[node]);
            if (box_[i].x1 > box_[i].x0) add(box_[i]);
        }
        raster_.target(m_->frame, m_->depth, &m_->raster);
        for (int r = 0; r < rects_; ++r) {
            const Rect R = list_[r];
            for (int y = R.y0; y < R.y1; ++y)
                for (int x = R.x0; x < R.x1; ++x) m_->frame[y * W + x] = m_->cache[y * W + x];
            raster_.clip(R.x0, R.y0, R.x1, R.y1);
            for (u32 i = 0; i < ITEMS; ++i) {
                const int node = Spec::items[i].node;
                if (node < 0 || !shot_[node].shown) continue;
                const Rect& b = box_[i];
                if (b.x1 <= R.x0 || b.x0 >= R.x1 || b.y1 <= R.y0 || b.y0 >= R.y1) continue;
                const int n = node_points(f, i, pts);
                paint_item(i, pts, n, node, shot_[node].shade | (shot_[node].paint << 8), shot_[node].scale, false);
            }
            drawn[r] = R;
        }
        raster_.target(m_->cache, m_->depth, &m_->raster);
        return rects_;
    }
    const u16* pixels() const { return m_->frame; }

private:
    static const int POINTS = 256;
    struct Shot { i32 x, y, scale, cos, sin; u32 shade, paint, path, tint; unsigned char shown; };
    static bool same(const Shot& a, const Shot& b) {
        return a.shown == b.shown && (!a.shown || (a.x == b.x && a.y == b.y && a.scale == b.scale && a.cos == b.cos &&
               a.sin == b.sin && a.shade == b.shade && a.paint == b.paint && a.path == b.path && a.tint == b.tint));
    }
    static bool live(u32 c, u32 base) { return c >= base && c < base + 4; }

    void shoot(const Fr& f, u32 k, const Legend& legend, Shot* s) const {
        const opxy::draw::Node& n = f.nodes[k];
        s->shown = !Spec::skip(k) && n.x < opxy::draw::hidden_x * opxy::draw::unit - opxy::draw::unit &&
                   n.y < opxy::draw::hidden_y * opxy::draw::unit - opxy::draw::unit && n.scale > 0;
        if (!s->shown) { s->x = s->y = s->scale = s->cos = s->sin = 0; s->shade = s->paint = s->path = s->tint = 0; return; }
        s->x = n.x >> 2; s->y = n.y >> 2;                   // Q10 px to 1/256 px
        s->scale = n.scale; s->cos = n.cos << 4; s->sin = n.sin << 4;
        s->shade = n.shade; s->paint = n.paint;
        s->path = 0;
        if (k < Fr::path_count)
            for (u32 j = 0; j < Fr::point_count; ++j)
                s->path = s->path * 31u + static_cast<u32>(f.paths[k].points[j].x) * 7u + static_cast<u32>(f.paths[k].points[j].y);
        const Controls c = Spec::controls(k);
        int knob = -1;
        if (live(c.a, legend.base)) knob = c.a;
        else if (live(c.b, legend.base)) knob = c.b;
        s->tint = knob < 0 ? 0u : 0x100u | static_cast<u32>(knob & 3) | (knob == legend.turned && legend.turned_age < 1229 ? 0x10u : 0u);
    }

    int still_points(u32 i, Point* pts) const {
        const auto& it = Spec::items[i];
        for (int j = 0; j < it.count && j < POINTS; ++j)
            pts[j] = {Spec::xy[2 * (it.first + j)] * 16, (Spec::xy[2 * (it.first + j) + 1] + OY * Spec::q) * 16};
        return it.count < POINTS ? it.count : POINTS;
    }
    int node_points(const Fr& f, u32 i, Point* pts) const {
        const auto& it = Spec::items[i];
        const u32 k = static_cast<u32>(it.node);
        const Shot& l = shot_[k];
        const i32 c = (l.cos * l.scale) >> 10, sn = (l.sin * l.scale) >> 10;   // Q14
        if (k < Fr::path_count) {
            for (u32 j = 0; j < Fr::point_count; ++j) {
                const i32 x = f.paths[k].points[j].x >> 2, y = f.paths[k].points[j].y >> 2;   // Q10 to 1/256 px
                pts[j] = {l.x + ((c * x - sn * y) >> 14), l.y + ((sn * x + c * y) >> 14) + OY * ONE};
            }
            return static_cast<int>(Fr::point_count);
        }
        const int n = it.count < POINTS ? it.count : POINTS;
        for (int j = 0; j < n; ++j) {
            const i32 x = Spec::xy[2 * (it.first + j)], y = Spec::xy[2 * (it.first + j) + 1];   // 1/16 px
            pts[j] = {l.x + ((c * x - sn * y) >> 10), l.y + ((sn * x + c * y) >> 10) + OY * ONE};
        }
        return n;
    }
    static Rect bound(const Point* p, int n, const Shot& s) {
        i32 x0 = 0x7fffffff, y0 = 0x7fffffff, x1 = -0x7fffffff, y1 = -0x7fffffff;
        for (int j = 0; j < n; ++j) {
            if (p[j].x < x0) x0 = p[j].x;
            if (p[j].x > x1) x1 = p[j].x;
            if (p[j].y < y0) y0 = p[j].y;
            if (p[j].y > y1) y1 = p[j].y;
        }
        const i32 pad = 3 + ((3 * s.scale) >> 10);              // the widest stroke, half of it, and the rim
        Rect r;
        const i32 a = (x0 >> 8) - pad, b = (y0 >> 8) - pad, c = (x1 >> 8) + pad + 1, d = (y1 >> 8) + pad + 1;
        r.x0 = static_cast<short>(a < 0 ? 0 : a > W ? W : a);
        r.y0 = static_cast<short>(b < BAND ? BAND : b > H ? H : b);
        r.x1 = static_cast<short>(c < 0 ? 0 : c > W ? W : c);
        r.y1 = static_cast<short>(d < 0 ? 0 : d > H ? H : d);
        if (r.y1 <= r.y0) r.x1 = r.x0;
        return r;
    }
    void add(Rect r) {
        if (r.x1 <= r.x0 || r.y1 <= r.y0) return;
        for (;;) {
            int hit = -1;
            for (int j = 0; j < rects_; ++j) {
                const Rect& q = list_[j];
                if (r.x0 <= q.x1 + 4 && q.x0 <= r.x1 + 4 && r.y0 <= q.y1 + 4 && q.y0 <= r.y1 + 4) { hit = j; break; }
            }
            if (hit < 0) break;
            r = join(r, list_[hit]);
            list_[hit] = list_[--rects_];
        }
        if (rects_ == RECTS) {
            int best = 0;
            i32 least = 0x7fffffff;
            for (int j = 0; j < rects_; ++j) {
                const i32 grow = area(join(r, list_[j])) - area(list_[j]);
                if (grow < least) { least = grow; best = j; }
            }
            r = join(r, list_[best]);
            list_[best] = list_[--rects_];
            add(r);
            return;
        }
        list_[rects_++] = r;
    }
    static Rect join(const Rect& a, const Rect& b) {
        Rect r;
        r.x0 = a.x0 < b.x0 ? a.x0 : b.x0; r.y0 = a.y0 < b.y0 ? a.y0 : b.y0;
        r.x1 = a.x1 > b.x1 ? a.x1 : b.x1; r.y1 = a.y1 > b.y1 ? a.y1 : b.y1;
        return r;
    }
    static i32 area(const Rect& r) { return (r.x1 - r.x0) * (r.y1 - r.y0); }

    // An outline's fill and stroke, as the OP-XY's renderer paints it: keep, its authored greys and width; stroke, the
    // swatch's stroke (its width, scaled) over its authored fill; fill and stroke, the swatch's both, where it has a fill.
    void paint_item(u32 i, const Point* pts, int n, int node, u32 look, i32 scale, bool still) {
        const auto& it = Spec::items[i];
        const u32 shade = look & 0xffu, paint = look >> 8;
        u32 fill = it.fill, stroke = it.stroke, width = it.width;
        if (node >= 0 && paint != opxy::draw::keep && shade < Spec::palette_count) {
            const auto& sw = Spec::palette[shade];
            stroke = sw.stroke;
            width = sw.width;
            if (paint == opxy::draw::fill_and_stroke && it.fill != Spec::none) fill = sw.fill;
        }
        const int alpha = it.alpha + (it.alpha >> 7);
        const u32 tint = node >= 0 ? shot_[node].tint : 0;
        if (fill != Spec::none) {
            raster_.begin();
            raster_.polygon(pts, n);
            if (still) raster_.paint(tinted(Spec::colour(node, i, fill, false), tint), alpha, static_cast<u16>(i), true);
            else raster_.paint(tinted(Spec::colour(node, i, fill, false), tint), alpha, static_cast<u16>(i), false);
        }
        if (stroke != Spec::none && width) {
            i32 w = (static_cast<i32>(width) * 32 * scale) >> 10;  // eighths of a px to 1/256 px, scaled
            if (w < 205) w = 205;                                  // kept to 0.8 px, so it stays seen
            raster_.begin();
            raster_.outline(pts, n, w);
            raster_.paint(tinted(Spec::colour(node, i, stroke, true), tint), alpha, static_cast<u16>(i), still);
        }
    }
    static u32 tinted(u32 rgb, u32 tint) {
        if (!(tint & 0x100u)) return rgb;
        return mix(rgb, KNOB_TINT[tint & 3u], (tint & 0x10u) ? 230 : 140);
    }

    HostMemory* m_;
    Raster raster_;
    u32 built_, banded_;
    Shot shot_[NODES];
    unsigned char changed_[NODES];
    Rect box_[ITEMS];
    Rect list_[RECTS];
    Point pts_[POINTS];
    int rects_;
};

}  // namespace field_screen

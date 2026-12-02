// effect_page.h - an OP-XY send effect's page and controls on the OP-1 Field (the frame side of effect_pack.h).
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Max Mockett
//
// Rows, as on Nexus's page: the knobs turn page 1 (the effect's four values), with shift page 2; a click of any knob
// turns the page to the shift row, whose four choices the knobs turn, and with shift the send level and the preset.
// The legend at the top names the four the knobs turn now in the knobs' colours, with a bar of each one's value, and
// the parts of the effect's screen they move are tinted to match.
//
// Threads: input on the key thread writes single words; changed and frame on the display thread do the rest.
#pragma once

#include "effect_pack.h"

namespace op1f_effect {

template <class FX>
struct Page {
    typedef Pack<FX> P;
    typedef typename FX::Frame Frame;
    typedef field_screen::DrawHost<typename FX::Spec, Frame> Host;

    static volatile u32 shown_where, shown_how, view_row, turned_control, turn_count, row_flips;
    static u32 seen_flips;
    static i32 row_age;          // ms since the page last turned between its rows (Q10 s, as turned_age)
    static volatile int detent_rest[4];
    static volatile u32 turned[PLACES], preset_index[PLACES], preset_pending[PLACES];
    static u32 kept_turns[PLACES], loaded;
    // the screen
    static Host host;
    static typename FX::DisplayState dstate;
    static Frame frame;
    static u32 attached, whole, last_ms, timed, seen_turns, said;
    static i32 turned_age;
    static field_screen::Rect blitted[Host::RECTS];
    static int blitted_count;
    static u32 legend_sig[2], text_sig[2];
    static u32 timing[8];        // a timing build's page: frames, the screen code, drawing, the rest, and the most of each

    // ---- keys and knobs (the key thread)
    static int input(const Op1fInput* e) {
        if (e->bytes < 36u || !e->mine) return 0;
        if (e->what == static_cast<u32>(OP1F_DOWN) && e->key >= static_cast<u32>(KEY_CLICK) && e->key < static_cast<u32>(KEY_CLICK) + 4u) {
            view_row = !view_row;                           // a click of any knob: the other rows
            row_flips = row_flips + 1u;
            return 1;
        }
        if (e->what != static_cast<u32>(OP1F_TURN) || e->key > 3u) return 0;
        const u32 row = (view_row ? 2u : 0u) + (e->shift ? 1u : 0u);
        turned_control = row * 4u + e->key;
        turn_count = turn_count + 1u;
        if (row == 0u) return 0;                            // page 1: the effect's own values, the unit turns them
        const u32 i = index_of(shown_where);
        const int rest = detent_rest[e->key] + e->turn;
        const int steps = rest / 1024;
        detent_rest[e->key] = rest - steps * 1024;
        if (!steps) return 1;
        volatile u32* r = P::rows[i];
        if (row == 1u) {
            int v = static_cast<int>(r[PAGE2 + e->key]) + steps * 328;   // a step of 1%
            r[PAGE2 + e->key] = static_cast<u32>(v < 0 ? 0 : v > 32767 ? 32767 : v);
        } else if (row == 2u) {
            const int top = static_cast<int>(FX::choices(e->key)) - 1;
            int v = static_cast<int>(r[SHIFT + e->key]) + steps;
            r[SHIFT + e->key] = static_cast<u32>(v < 0 ? 0 : v > top ? top : v);
        } else if (e->key == 0u) {
            int v = static_cast<int>(r[MIX]) + steps;
            r[MIX] = static_cast<u32>(v < 0 ? 0 : v > 100 ? 100 : v);
        } else if (e->key == 1u && FX::preset_count()) {
            const int top = static_cast<int>(FX::preset_count()) - 1;
            int v = static_cast<int>(preset_index[i]) + steps;
            preset_index[i] = static_cast<u32>(v < 0 ? 0 : v > top ? top : v);
            preset_pending[i] = preset_index[i] + 1u;
        } else {
            return 1;
        }
        turned[i] = turned[i] + 1u;
        return 1;
    }

    static void shown(unsigned where, unsigned how) {
        shown_where = where;
        shown_how = how;
        if (!how) view_row = 0;
    }

    // ---- keeping the row in the sound (level 7)
    static bool keep_of(u32 i, unsigned* where, unsigned* which) {
        if (i < 8u) { *where = OP1F_KEEP_SYNTH; *which = i; return true; }
        if (i < 16u) { *where = OP1F_KEEP_DRUM; *which = i - 8u; return true; }
        if (i == MASTER) { *where = 8u /* OP1F_KEEP_MASTER */; *which = 0; return true; }
        return false;
    }
    static void changed(unsigned where, unsigned which, unsigned how) {
        u32 i = 32u;
        if (where == static_cast<unsigned>(OP1F_KEEP_SYNTH) && which < 8u) i = which;
        else if (where == static_cast<unsigned>(OP1F_KEEP_DRUM) && which < 8u) i = 8u + which;
        else if (where == 8u) i = MASTER;
        if (i >= PLACES) return;
        if (how == static_cast<unsigned>(OP1F_KEPT_LOADED) || how == static_cast<unsigned>(OP1F_KEPT_START) ||
            how == static_cast<unsigned>(OP1F_KEPT_DROPPED) || how == static_cast<unsigned>(OP1F_KEPT_ENGINE))
            loaded |= 1u << i;
    }
    static void row_text(u32 i, char* t) {
        char* p = t;
        *p++ = '[';
        for (u32 k = 0; k < ROW; ++k) {
            u32 v = P::rows[i][k];
            char d[6];
            int n = 0;
            do { d[n++] = static_cast<char>('0' + v % 10u); v /= 10u; } while (v);
            while (n) *p++ = d[--n];
            if (k + 1 < ROW) *p++ = ',';
        }
        *p++ = ']';
        *p = 0;
    }
    static bool row_parse(const char* t, u32* out) {
        u32 n = 0;
        while (*t == ' ') ++t;
        if (*t++ != '[') return false;
        while (n < ROW) {
            while (*t == ' ') ++t;
            if (*t < '0' || *t > '9') return false;
            u32 v = 0;
            while (*t >= '0' && *t <= '9') { v = v * 10u + static_cast<u32>(*t - '0'); if (v > 100000u) v = 100000u; ++t; }
            out[n++] = v;
            while (*t == ' ') ++t;
            if (n < ROW && *t++ != ',') return false;
        }
        return *t == ']';
    }
    static void take(u32 i) {
        unsigned where, which;
        if (!keep_of(i, &where, &which)) return;
        char text[96];
        const int got = op1f_value_get(FX::card(), where, which, FX::key(), text, sizeof text);
        if (got == OP1F_NOT_NOW) return;
        u32 v[ROW];
        if (got > 0 && row_parse(text, v)) {
            for (u32 k = 0; k < 4; ++k) P::rows[i][PAGE2 + k] = v[PAGE2 + k] > 32767u ? 32767u : v[PAGE2 + k];
            for (u32 k = 0; k < 4; ++k) P::rows[i][SHIFT + k] = v[SHIFT + k] >= FX::choices(k) ? FX::choices(k) - 1u : v[SHIFT + k];
            P::rows[i][MIX] = v[MIX] > 100u ? 100u : v[MIX];
        } else {
            P::defaults(i);                                  // a sound without a row: the effect's defaults
        }
        kept_turns[i] = turned[i] - 1u;                     // written back at once, so the sound holds it
        loaded &= ~(1u << i);
    }
    static void keep(u32 i) {
        if (turned[i] == kept_turns[i]) return;
        unsigned where, which;
        if (!keep_of(i, &where, &which)) { kept_turns[i] = turned[i]; return; }
        char text[96];
        row_text(i, text);
        if (op1f_value_set(FX::card(), where, which, FX::key(), text) == OP1F_NOT_NOW) return;
        kept_turns[i] = turned[i];
    }
    // A preset picked on the page: its eight page controls, the first four through the unit as if turned.
    static void apply(u32 i, u32 place) {
        const u32 p = preset_pending[i];
        if (!p) return;
        preset_pending[i] = 0;
        const u32 n = p - 1u;
        if (n >= FX::preset_count()) return;
        for (u32 k = 0; k < 4; ++k) op1f_param_set(FX::card(), FX::ask(), place, k, FX::preset(n, k));
        for (u32 k = 0; k < 4; ++k) P::rows[i][PAGE2 + k] = FX::preset(n, 4 + k);
        turned[i] = turned[i] + 1u;
    }

    // ---- the frame function
    static void run(const Op1fFrame* now) {
        if (now->bytes < 40u) return;
        if (!P::ready) {
            for (u32 i = 0; i < PLACES; ++i) P::defaults(i);
            P::ready = 1;
        }
        if (!said) {
            said = 1;
            op1f_log(3, FX::tag(), 1, "%s: the OP-XY's effect, its sound bit for bit as released; its page drawn from its own screen code", FX::name());
        }
        const u32 riding = op1f_riding(FX::card(), FX::ask());
        for (u32 i = 0; i < PLACES; ++i) {
            const u32 bit = 1u << i;
            if (loaded & bit) take(i);
            if (riding & bit) {
                apply(i, i);
                keep(i);
            }
        }
        if (!stood) {
            if (op1f_page_stand_in(FX::card(), FX::ask(), 0)) stood = 1;
            return;
        }
        const u32 how = shown_how, where = shown_where;
        if (now->page == FX::card() && now->canvas && (how & static_cast<u32>(OP1F_SHOWN_UP)))
            draw(now, where, how);
        else if (attached)
            host.build(48);
        if (FX_TIMING && (now->frame & 255u) == 0u) say_timing();
    }
    static void say_timing() {
        const u32 n = P::timed_blocks, sum = P::timed_sum, most = P::timed_most;
        P::timed_blocks = 0; P::timed_sum = 0; P::timed_most = 0;
        if (n) op1f_log(3, FX::tag(), 2, "%s: timing: %u blocks; process %u cycles on average, %u most", FX::name(), n, sum / n, most);
        if (timing[0])
            op1f_log(3, FX::tag(), 3, "%s: page: %u frames drawn; the screen code %u cycles on average, drawing %u, the rest %u; most %u, %u, %u",
                     FX::name(), timing[0], timing[1] / timing[0], timing[2] / timing[0], timing[3] / timing[0], timing[4], timing[5], timing[6]);
        for (u32 k = 0; k < 8; ++k) timing[k] = 0;
    }
    static void add_time(u32 part, u32 took) {
        timing[1 + part] += took;
        if (took > timing[4 + part]) timing[4 + part] = took;
    }

    static unsigned ink(u32 rgb) { return OP1F_COLOUR((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255); }
    static void number(char* t, u32 v) {
        char d[8];
        int n = 0;
        do { d[n++] = static_cast<char>('0' + v % 10u); v /= 10u; } while (v);
        int k = 0;
        while (n) t[k++] = d[--n];
        t[k] = 0;
    }
    // Each of the four live controls' name, value (0..100) and caption.
    static void legend_cell(u32 c, u32 i, const char** name, u32* value, char* caption) {
        const volatile u32* r = P::rows[i];
        caption[0] = 0;
        if (c < 4u) {
            int v = 0;
            if (op1f_param_heard(FX::card(), FX::ask(), shown_where, c, &v) != 0) v = 0;
            *name = FX::name_of(c);
            *value = static_cast<u32>((v * 100 + 16383) / 32767);
            number(caption, *value);
        } else if (c < 8u) {
            *name = FX::name_of(c);
            *value = (r[PAGE2 + c - 4u] * 100u + 16383u) / 32767u;
            number(caption, *value);
        } else if (c < 12u) {
            const u32 k = c - 8u, n = FX::choices(k);
            *name = FX::name_of(c);
            *value = n > 1u ? r[SHIFT + k] * 100u / (n - 1u) : 0u;
            const char* label = FX::label(k, r[SHIFT + k]);
            u32 j = 0;
            for (; label[j] && j < 9u; ++j) caption[j] = label[j];
            caption[j] = 0;
        } else if (c == 12u) {
            *name = "mix";
            *value = r[MIX];
            number(caption, *value);
        } else if (c == 13u && FX::preset_count()) {
            *name = "preset";
            const u32 n = FX::preset_count();
            *value = n > 1u ? preset_index[i] * 100u / (n - 1u) : 0u;
            const char* label = FX::preset_name(preset_index[i]);
            u32 j = 0;
            for (; label[j] && j < 12u; ++j) caption[j] = label[j];
            caption[j] = 0;
        } else {
            *name = "";
            *value = 0;
        }
    }
    // The shift row's legend (a click of a knob), drawn so that it reads as another row at once: each knob's cell a
    // panel in its colour, the module's name small over the effect it runs now, large, and a dot for each of its
    // choices, the chosen one lit; with shift held the same panels for the send level and the preset. The first two
    // cells say what shift does there. For a moment after the click the panels are brighter.
    static void row_legend(void* canvas, u32 base, u32 i, int turned_now, i32 age, bool fresh) {
        const unsigned dim = OP1F_COLOUR(0x8a, 0x90, 0x96), dot = OP1F_COLOUR(0x37, 0x3d, 0x42);
        for (u32 k = 0; k < 4; ++k) {
            const u32 c = base + k;
            const char* name;
            u32 value;
            char caption[16];
            legend_cell(c, i, &name, &value, caption);
            if (!name[0]) continue;
            const int x = 8 + 120 * static_cast<int>(k);
            const u32 ink_rgb = field_screen::KNOB_INK[k];
            const unsigned colour = ink(ink_rgb);
            op1f_paint_box(canvas, x - 4, 2, 112, 37, ink(field_screen::mix(field_screen::BAND_COLOUR, ink_rgb, fresh ? 150 : 56)));
            op1f_paint_box(canvas, x - 4, 2, 112, 2, colour);
            char title[16];
            u32 n = 0;
            if (c == 12u) { const char* t = "SEND"; while (t[n]) { title[n] = t[n]; ++n; } }
            else for (; name[n] && n < 15u; ++n) title[n] = static_cast<char>(name[n] >= 'a' && name[n] <= 'z' ? name[n] - 32 : name[n]);
            title[n] = 0;
            op1f_paint_text(canvas, x, 7, title, dim, 1);
            const bool hot = static_cast<int>(c) == turned_now && age < 1229;
            op1f_paint_text(canvas, x, 17, caption, hot ? OP1F_COLOUR(0xff, 0xff, 0xff) : colour, 2);
            if (c < 12u) {
                const u32 count = FX::choices(k), at = P::rows[i][SHIFT + k];
                for (u32 j = 0; j < count; ++j)
                    op1f_paint_box(canvas, x + 5 * static_cast<int>(j), 34, 3, 3, j == at ? colour : dot);
                if (k < 2u && FX::preset_count()) op1f_paint_text(canvas, x + 104 - (k ? 71 : 53), 32, k ? "shift=preset" : "shift=mix", dim, 1);
            } else {
                op1f_paint_box(canvas, x, 35, 100, 2, dot);
                op1f_paint_box(canvas, x, 35, static_cast<int>(value > 100u ? 100u : value), 2, colour);
            }
        }
    }
    static void legend(void* canvas, u32 base, u32 i, int turned_now, i32 age) {
        for (u32 k = 0; k < 4; ++k) {
            const u32 c = base + k;
            const char* name;
            u32 value;
            char caption[16];
            legend_cell(c, i, &name, &value, caption);
            if (!name[0]) continue;
            const int x = 8 + 120 * static_cast<int>(k);
            const unsigned colour = ink(field_screen::KNOB_INK[k]);
            op1f_paint_text(canvas, x, 6, name, colour, 2);
            op1f_paint_box(canvas, x, 25, 100, 2, OP1F_COLOUR(0x37, 0x3d, 0x42));
            op1f_paint_box(canvas, x, 25, static_cast<int>(value > 100u ? 100u : value), 2, colour);
            if (static_cast<int>(c) == turned_now && age < 1229) op1f_paint_text(canvas, x + 2, 31, caption, OP1F_COLOUR(0xcd, 0xd0, 0xc2), 1);
        }
    }

    // The effect's own text slots past the header (16 on), in the base's font over the frame.
    static void texts(void* canvas) {
        for (u32 s = 16; s < Frame::text_count && s < FX::Spec::text_count; ++s) {
            const opxy::draw::Text& t = frame.texts[s];
            if (!t.chars[0]) continue;
            const auto& slot = FX::Spec::texts[s];
            const int scale = slot.size >= 16 ? 2 : 1;
            int n = 0;
            while (t.chars[n] && n < 23) ++n;
            const int width = (6 * n - 1) * scale;
            int x = (t.x >> 10);
            if (slot.anchor == 1) x -= width / 2;
            else if (slot.anchor == 2) x -= width;
            const int y = (t.y >> 10) + field_screen::OY - 7 * scale;
            if (x > field_screen::W || y < field_screen::BAND || y > field_screen::H) continue;
            op1f_paint_text(canvas, x, y, t.chars, ink(FX::Spec::text_colour(s, slot.grey)), scale);
        }
    }
    static u32 texts_signature() {
        u32 h = 2166136261u;
        for (u32 s = 16; s < Frame::text_count; ++s) {
            h = (h ^ static_cast<u32>(frame.texts[s].x)) * 16777619u;
            h = (h ^ static_cast<u32>(frame.texts[s].y)) * 16777619u;
            for (u32 k = 0; k < 8 && frame.texts[s].chars[k]; ++k) h = (h ^ static_cast<unsigned char>(frame.texts[s].chars[k])) * 16777619u;
        }
        return h;
    }

    static void draw(const Op1fFrame* now, u32 place, u32 how) {
        if (!attached) {
            void* m = op1f_memory(FX::card(), FX::memory_ask());
            if (!m) return;
            host.attach(static_cast<field_screen::HostMemory*>(m));
            attached = 1;
        }
        if (!host.build(48)) return;
        const u32 i = index_of(place);
        const u32 ms = now->ms;
        const bool draw_now = !whole || (now->frame & 1u) == 0u;   // the screen moves 30 times a second
        i32 dt = 0;
        if (draw_now) {
            dt = timed ? static_cast<i32>(ms - last_ms) : 0;
            dt = dt <= 0 ? 0 : dt >= 100 ? 102 : (dt * 1024 + 500) / 1000;
            last_ms = ms;
            timed = 1;
        }
        const u32 turns = turn_count;
        if (turns != seen_turns) { seen_turns = turns; turned_age = 0; } else if (turned_age < (1 << 20)) turned_age += dt;
        const u32 flips = row_flips;
        if (flips != seen_flips) { seen_flips = flips; row_age = 0; } else if (row_age < (1 << 20)) row_age += dt;
        const bool fresh_row = view_row && row_age < 307;   // about 0.3 s
        const u32 base = (view_row ? 8u : 0u) + (now->shift ? 4u : 0u);
        field_screen::Legend g;
        g.base = base;
        g.turned = turned_age < 1229 ? static_cast<int>(turned_control) : -1;
        g.turned_age = turned_age;

        op1f_page_hold(FX::card(), 0);
        const u32 held = op1f_frame_held(now);
        field_screen::Rect rects[Host::RECTS];
        int n = 0;
        if (draw_now) {
            // The effect's screen code, as on the OP-XY: its controls' words, the row it shows, the time since.
            opxy::draw::Input in;
            __builtin_memset(&in, 0, sizeof in);
            const volatile u32* r = P::rows[i];
            i32 words[8];
            for (u32 k = 0; k < 4; ++k) {
                int v = 0;
                if (op1f_param_heard(FX::card(), FX::ask(), place, k, &v) != 0) v = 0;
                words[k] = page_word(v);
                words[4 + k] = page_word(static_cast<i32>(r[PAGE2 + k]));
            }
            const u32 page = now->shift && !view_row ? 1u : 0u;
            for (u32 k = 0; k < 4; ++k) { in.parameters[k] = words[page * 4 + k]; in.shown[k] = static_cast<unsigned char>(page * 4 + k); }
            for (u32 k = 0; k < 8; ++k) in.slots[k] = words[k];
            in.elapsed = dt;
            in.track = place;
            in.held_notes = opxy::draw::notes_unavailable;
            in.shift = view_row ? 1u : 0u;
            for (u32 k = 0; k < 4; ++k) in.choices[k] = static_cast<unsigned char>(r[SHIFT + k]);
            in.amp.attack = in.amp.decay = in.amp.sustain = in.amp.release = opxy::draw::envelope_unavailable;
            const u32 c0 = FX_TIMING ? op1f_effect_cycles() : 0u;
            FX::display(dstate, in, frame);
            const u32 c1 = FX_TIMING ? op1f_effect_cycles() : 0u;
            n = host.frame(frame, g, !whole, rects);
            whole = 1;
            if (FX_TIMING) { timing[0] += 1u; add_time(0, c1 - c0); add_time(1, op1f_effect_cycles() - c1); }
        }
        const u32 c2 = FX_TIMING ? op1f_effect_cycles() : 0u;
        const field_screen::u16* px = host.pixels();
        int touched = 0;
        if (!held) {
            op1f_paint_block(now->canvas, 0, 0, field_screen::W, field_screen::H, px, field_screen::W, -1);
            touched = 3;
        } else {
            for (int pass = 0; pass < 2; ++pass) {
                const field_screen::Rect* list = pass ? blitted : rects;
                const int count = pass ? blitted_count : n;
                for (int k = 0; k < count; ++k) {
                    const field_screen::Rect& R = list[k];
                    op1f_paint_block(now->canvas, R.x0, R.y0, R.x1 - R.x0, R.y1 - R.y0, px + R.y0 * field_screen::W + R.x0, field_screen::W, -1);
                    if (R.y0 < field_screen::BAND) touched |= 1;
                    touched |= 2;                           // the effect's texts may lie under it
                }
            }
        }
        for (int k = 0; k < n; ++k) blitted[k] = rects[k];
        blitted_count = n;
        u32 sig = base * 2654435761u + static_cast<u32>(g.turned + 1) * 40503u + i * 977u;
        for (u32 k = 0; k < ROW; ++k) sig = sig * 31u + P::rows[i][k];
        for (u32 k = 0; k < 4; ++k) { int v = 0; op1f_param_heard(FX::card(), FX::ask(), place, k, &v); sig = sig * 31u + static_cast<u32>(v); }
        const bool off = (how & static_cast<u32>(OP1F_SHOWN_OFF)) != 0;
        sig = sig * 31u + (off ? 1u : 0u);
        sig = sig * 31u + (fresh_row ? 1u : 0u);
        if (sig != legend_sig[0] || sig != legend_sig[1] || (touched & 1)) {
            op1f_paint_block(now->canvas, 0, 0, field_screen::W, field_screen::BAND, px, field_screen::W, -1);
            if (base >= 8u) row_legend(now->canvas, base, i, g.turned, turned_age, fresh_row);
            else legend(now->canvas, base, i, g.turned, turned_age);
            // The effect switched off: said in the legend's corner, which is drawn again when it changes.
            if (off) op1f_paint_text(now->canvas, field_screen::W - 8 - 17, 31, "off", ink(field_screen::KNOB_INK[3]), 1);
        }
        legend_sig[1] = legend_sig[0];
        legend_sig[0] = sig;
        const u32 ts = texts_signature();
        if (ts != text_sig[0] || ts != text_sig[1] || (touched & 2)) texts(now->canvas);
        text_sig[1] = text_sig[0];
        text_sig[0] = ts;
        if (FX_TIMING) add_time(2, op1f_effect_cycles() - c2);
    }
    static u32 stood;
};

#define OP1F_EFFECT_PAGE_STATIC(T, name) template <class FX> T Page<FX>::name
OP1F_EFFECT_PAGE_STATIC(volatile u32, shown_where);
OP1F_EFFECT_PAGE_STATIC(volatile u32, shown_how);
OP1F_EFFECT_PAGE_STATIC(volatile u32, view_row);
OP1F_EFFECT_PAGE_STATIC(volatile u32, turned_control);
OP1F_EFFECT_PAGE_STATIC(volatile u32, turn_count);
OP1F_EFFECT_PAGE_STATIC(volatile u32, row_flips);
OP1F_EFFECT_PAGE_STATIC(u32, seen_flips);
OP1F_EFFECT_PAGE_STATIC(i32, row_age);
template <class FX> volatile int Page<FX>::detent_rest[4];
template <class FX> volatile u32 Page<FX>::turned[PLACES];
template <class FX> volatile u32 Page<FX>::preset_index[PLACES];
template <class FX> volatile u32 Page<FX>::preset_pending[PLACES];
template <class FX> u32 Page<FX>::kept_turns[PLACES];
OP1F_EFFECT_PAGE_STATIC(u32, loaded);
template <class FX> typename Page<FX>::Host Page<FX>::host;
template <class FX> typename FX::DisplayState Page<FX>::dstate;
template <class FX> typename FX::Frame Page<FX>::frame;
OP1F_EFFECT_PAGE_STATIC(u32, attached);
OP1F_EFFECT_PAGE_STATIC(u32, whole);
OP1F_EFFECT_PAGE_STATIC(u32, last_ms);
OP1F_EFFECT_PAGE_STATIC(u32, timed);
OP1F_EFFECT_PAGE_STATIC(u32, seen_turns);
OP1F_EFFECT_PAGE_STATIC(u32, said);
OP1F_EFFECT_PAGE_STATIC(u32, stood);
OP1F_EFFECT_PAGE_STATIC(i32, turned_age);
template <class FX> field_screen::Rect Page<FX>::blitted[Page<FX>::Host::RECTS];
OP1F_EFFECT_PAGE_STATIC(int, blitted_count);
template <class FX> u32 Page<FX>::legend_sig[2];
template <class FX> u32 Page<FX>::text_sig[2];
template <class FX> u32 Page<FX>::timing[8];
#undef OP1F_EFFECT_PAGE_STATIC

}  // namespace op1f_effect

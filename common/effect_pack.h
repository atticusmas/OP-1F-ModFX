// effect_pack.h - an OP-XY send effect, unchanged, as an open-field effect for the OP-1 Field.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Max Mockett
//
// The OP-XY runs a send effect once a 64-frame block at 44.1 kHz on its send's signal, and the effect writes only the
// wet return; the OP-1 Field runs a pack's effect once a 64-frame block at 44.1 kHz on a sound's signal or the master
// bus, in place. So the effect's own code runs as it is, on the same blocks, and this adds what the OP-XY's mixer did:
// the sound's own signal goes on as it was, and the effect's return joins it at the send level (`mix`).
//
// Controls. The OP-1 Field gives an effect four values: the four knobs, which its LFOs move and a sound keeps. They
// are the effect's page 1. The rest are kept by the pack in the sound (level 7, `<effect>_row`): page 2's four
// (shift and the knobs), the shift row's four choices (a click of any knob, then the knobs) and the send level (then
// shift and the first knob); the second knob there picks one of the effect's named presets, which sets the eight page
// controls. Each is handed to the effect as the OP-XY's word for it.
//
// Its stack. The effect's process runs on a stack of the pack's own in its working memory (common/stack.s): Open
// Field allows 1 KiB of the audio thread's, and the OP-XY's effects take about as much or more.
//
// Its screen. The effect's own display code fills an opxy::draw::Frame as on the OP-XY; drawhost.h draws it in colour.
//
// FX, a struct the effect's pack gives: State, DisplayState, Frame, buffer_words, initialize(), process(), display(),
// the Spec drawhost.h takes, and the names, choices and presets in fxdata.
#pragma once

#include "build_r6e_card.h"
#include "drawhost.h"
#include <opxy/effect.hpp>
#include <opxy/q31.hpp>

extern "C" void op1f_on_stack(void (*fn)(void*), void* arg, void* top) OP1F_NAMED("op1f_on_stack");

// A timing build (tools/build.py --timing) logs what process and the page cost, about every four seconds; released
// packs keep the log quiet.
#ifndef FX_TIMING
#define FX_TIMING 0
#endif
#ifdef OP1F_HOST
static inline unsigned op1f_effect_cycles() { return 0; }
#else
static inline unsigned op1f_effect_cycles() { unsigned c; __asm__ volatile("%0 = CYCLES;" : "=d"(c)); return c; }
#endif

namespace op1f_effect {
using opxy::i32;
using opxy::u32;

enum { FRAMES = 64, PLACES = 18, ROW = 9, MASTER = 16, OTHER = 17, KEY_CLICK = 54 };
// A row's members: page 2's four knob words, the shift row's four choices, the send level 0..100.
enum { PAGE2 = 0, SHIFT = 4, MIX = 8 };
const u32 STACK_WORDS = 2048;                       // 8 KiB for the effect's process and what it calls
const u32 QUIET_BLOCKS = 690;                       // a second of silence ends a tail's processing
const u32 MIX_DEFAULT = 50;

// The OP-XY's control word for a 15-bit knob word: round(word x 0x7fffffff / 32767).
inline i32 page_word(i32 knob) {
    const u32 w = knob < 0 ? 0u : knob > 32767 ? 32767u : static_cast<u32>(knob);
    return static_cast<i32>(w * 65538u + (w >= 16384u ? 1u : 0u));
}
// A choice's word, the middle of its bucket (open-xy sdk/platform/opxy-1.2.1/shift_row.hpp).
inline i32 choice_word(u32 c, u32 count) {
    const u32 bucket = 0x7fffffffu / count;
    return static_cast<i32>((c >= count ? count - 1 : c) * bucket + bucket / 2);
}
// round(x x 0x7fffffff / 100) for a step 0..100 (synth_shift.hpp's amount).
inline i32 amount_word(u32 f) {
    return f >= 100u ? 0x7fffffff : static_cast<i32>(f * 21474836u + (((f * 47u + 50u) * 5243u) >> 19));
}

// The effect's working memory: its state, its buffer, the block's dry and wet, its stack, and what the pack keeps.
struct Meta { u32 quiet, ticks, stack_used; };

template <class FX>
struct Layout {
    static const u32 state = 0;
    static const u32 buffer = (sizeof(typename FX::State) + 31u) & ~31u;
    static const u32 dry = buffer + FX::buffer_words * 4u;
    static const u32 wet = dry + 2u * FRAMES * 4u;
    static const u32 stack = wet + 2u * FRAMES * 4u;
    static const u32 meta = stack + STACK_WORDS * 4u;
    static const u32 bytes = meta + ((sizeof(Meta) + 31u) & ~31u);
};

// What one process call needs, handed through the stack switch.
template <class FX>
struct Call {
    typename FX::State* state;
    opxy::Buffer buffer;
    opxy::Transport transport;
    i32* left;
    i32* right;
    const i32* words;
};
template <class FX>
void call(void* p) {
    Call<FX>* c = static_cast<Call<FX>*>(p);
    FX::process(*c->state, c->buffer, c->transport, c->left, c->right, c->words);
}

// The place's index into the rows: a synth slot 0..7, a drum slot 8..15, the master 16, anything else 17.
inline u32 index_of(u32 place) { return place <= 16u ? place : static_cast<u32>(OTHER); }

template <class FX>
struct Pack {
    static volatile u32 rows[PLACES][ROW];
    static volatile u32 ready;                          // the rows hold their defaults
    static volatile u32 timed_blocks, timed_sum, timed_most;   // a timing build's count of process's cycles

    static void defaults(u32 i) {
        for (u32 k = 0; k < 4; ++k) rows[i][PAGE2 + k] = FX::page_default(4 + k);
        for (u32 k = 0; k < 4; ++k) rows[i][SHIFT + k] = FX::shift_default(k);
        rows[i][MIX] = MIX_DEFAULT;
    }

    // ---- the audio thread: one block, in place
    static void process(const Op1fEffectBlock* b) {
        if (b->bytes < 44u || !b->state) return;
        unsigned char* mem = static_cast<unsigned char*>(b->state);
        typedef Layout<FX> L;
        typename FX::State* state = reinterpret_cast<typename FX::State*>(mem + L::state);
        i32* dry = reinterpret_cast<i32*>(mem + L::dry);
        i32* wet = reinterpret_cast<i32*>(mem + L::wet);
        Meta* meta = reinterpret_cast<Meta*>(mem + L::meta);
        if (b->fresh) {
            FX::initialize(*state);
            meta->quiet = 0;
            meta->ticks = 0;
        }
        if (!b->on && meta->quiet >= QUIET_BLOCKS) return;  // its tail has died away: the sound passes as it is
        const u32 started = FX_TIMING ? op1f_effect_cycles() : 0u;
        const u32 i = index_of(b->place);
        const volatile u32* row = rows[i];
        i32 words[12];
        for (u32 k = 0; k < 4; ++k) words[k] = page_word(b->values[k]);
        for (u32 k = 0; k < 4; ++k) words[4 + k] = page_word(static_cast<i32>(row[PAGE2 + k]));
        for (u32 k = 0; k < 4; ++k) words[8 + k] = choice_word(row[SHIFT + k], FX::choices(k));
        // The effect's input: the sound, or silence while it rings out switched off. Its wet return replaces it.
        for (u32 k = 0; k < FRAMES; ++k) {
            dry[2 * k] = b->left[k];
            dry[2 * k + 1] = b->right[k];
            wet[k] = b->on ? b->left[k] : 0;
            wet[FRAMES + k] = b->on ? b->right[k] : 0;
        }
        Call<FX> c;
        c.state = state;
        c.buffer.words = reinterpret_cast<i32*>(mem + L::buffer);
        c.buffer.count = FX::buffer_words;
        c.transport = transport(b, meta);
        c.left = wet;
        c.right = wet + FRAMES;
        c.words = words;
        op1f_on_stack(call<FX>, &c, mem + L::meta);    // the stack's top: one past its last word
        // The send's return joins the sound at the send level.
        const i32 level = amount_word(row[MIX]);
        i32 loudest = 0;
        for (u32 k = 0; k < FRAMES; ++k) {
            const i32 l = opxy::q31::multiply(wet[k], level), r = opxy::q31::multiply(wet[FRAMES + k], level);
            b->left[k] = opxy::q31::add(dry[2 * k], l);
            b->right[k] = opxy::q31::add(dry[2 * k + 1], r);
            const i32 al = l < 0 ? -l : l, ar = r < 0 ? -r : r;
            if (al > loudest) loudest = al;
            if (ar > loudest) loudest = ar;
        }
        meta->quiet = b->on || loudest > (1 << 16) ? 0u : meta->quiet + 1u;
        if (FX_TIMING) {
            const u32 took = op1f_effect_cycles() - started;
            timed_blocks = timed_blocks + 1u;
            timed_sum = timed_sum + took;
            if (took > timed_most) timed_most = took;
        }
    }

    // The OP-XY's transport from the OP-1 Field's: tempo in tenths of a BPM from the length of a 96th of a beat (44,100
    // frames a second, Q18), and the 96ths counted while the tape plays.
    static opxy::Transport transport(const Op1fEffectBlock* b, Meta* meta) {
        opxy::Transport t;
        const u32 period = b->period;                 // frames a 96th, Q18
        t.bpm_x10 = period >= (1u << 10) ? (275625u << 13) / (period >> 5) : 0u;   // 44100 x 60 x 10 / 96 / frames
        if (t.bpm_x10 < 200u || t.bpm_x10 > 3000u) t.bpm_x10 = 0;
        t.playing = b->playing != 0;
        if (t.playing && period >= (1u << 10)) meta->ticks += (FRAMES << 24) / (period >> 10);  // 96ths, Q16
        t.ticks96 = meta->ticks >> 16;
        return t;
    }
};
template <class FX> volatile u32 Pack<FX>::rows[PLACES][ROW];
template <class FX> volatile u32 Pack<FX>::ready;
template <class FX> volatile u32 Pack<FX>::timed_blocks;
template <class FX> volatile u32 Pack<FX>::timed_sum;
template <class FX> volatile u32 Pack<FX>::timed_most;

}  // namespace op1f_effect

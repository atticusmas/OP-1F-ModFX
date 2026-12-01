// parity.cpp - the OP-1 Field pack plays what the OP-XY plays: an effect driven the OP-XY's way against the pack's.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Max Mockett
//
// Built twice by tests/run.sh, in Docker on Linux, with OP1F_HOST defined: once for Lint and once for Chroma
// (FX_NS, FX_TYPE, FX_CARD, FX_TRANSPORT and EFFECT_PACK name the effect), with open-xy's OS 1.2.1 platform folder on
// the include path for the OP-XY's own shift-row formula.
//
// The OP-XY side ("reference") does what open-xy's send-effect adapter does (sdk/platform/opxy-1.2.1/fx_object.cpp.in
// and tooling/adapters.py): initialize on the send's init; each 64-frame block, process on the send's signal in place
// with the eight page words (round(word x 0x7fffffff / 32767)) and the shift row's four (shift_row::midpoint of each
// choice), and, for Chroma, the transport. The send's return joins the dry signal at the send level, as the OP-XY's
// mixer adds a send's return: here dry + q31::multiply(return, round(level x 0x7fffffff / 100)).
//
// The OP-1 Field side ("pack") calls the pack's own process (common/effect_pack.h) with what the unit hands an effect:
// an Op1fEffectBlock with the four knob values, on, fresh, the tempo's period and play state, and its working memory.
//
// Checks:
//   1. Words: the pack's page, choice and level words equal the OP-XY's for every knob value, choice and level.
//   2. Transport: the tempo the pack hands Chroma is within a tenth of a BPM of the unit's period, and the 96ths it
//      counts within one of the exact count, from 20 to 300 BPM.
//   3. Bit for bit: for every preset, every shift choice, knob sweeps, the send level, places, switching off and on and
//      starting anew, the pack's wet return and its output equal the OP-XY's, sample for sample.
//   4. The one difference by design: once the effect is switched off and its return has stayed below 2^16 (-90 dB) for
//      a second, the pack stops calling it, as open-field asks of a tail. The OP-XY would go on: the test checks its
//      return in those blocks stays below 2^16, then runs the OP-XY's side without them too, so that the rest compares
//      bit for bit.
// Exits 1 on any failure.

#include EFFECT_PACK
#include "host_base.h"
#include "shift_row.hpp"

#include <cmath>
#include <vector>

extern "C" const Op1fCard FX_CARD = {};

using op1f_effect::i32;
using op1f_effect::u32;
typedef op1f_effect::Layout<FX_TYPE> L;
namespace row = opxy::platform::shift_row;

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { std::printf("FAIL: " __VA_ARGS__); std::printf("\n"); if (++failures > 20) std::exit(1); } } while (0)

static i32 opxy_page_word(int knob) { return static_cast<i32>(std::llround(knob / 32767.0 * 2147483647.0)); }
static i32 opxy_level(u32 f) { return static_cast<i32>(std::llround(f / 100.0 * 2147483647.0)); }

// ---------------------------------------------------------------- 1. words
static void check_words() {
    for (int k = 0; k <= 32767; ++k) CHECK(op1f_effect::page_word(k) == opxy_page_word(k), "page word %d", k);
    unsigned char counts[4];
    for (u32 c = 0; c < 4; ++c) counts[c] = FX_NS::fxdata::choices[c];
    for (u32 c = 0; c < 4; ++c)
        for (u32 v = 0; v < counts[c]; ++v) {
            // The OP-XY packs the four choices into one word and hands the effect each one's bucket middle.
            u32 fields[4] = {0, 0, 0, 0};
            fields[c] = v;
            u32 back[4];
            row::decode(row::encode(fields, counts, 4), counts, 4, back);
            CHECK(op1f_effect::choice_word(v, counts[c]) == row::midpoint(back[c], counts[c]), "choice %u of control %u", v, c);
        }
    for (u32 f = 0; f <= 100; ++f) CHECK(op1f_effect::amount_word(f) == opxy_level(f), "level %u", f);
    std::printf("words: 32768 knob values, every choice of the four shift controls and 101 levels as the OP-XY's\n");
}

// ---------------------------------------------------------------- 2. transport
static void check_transport() {
    double worst_bpm = 0, worst_ticks = 0;
    for (double bpm = 20; bpm <= 300; bpm += 0.37) {
        const double frames96 = 44100.0 * 60.0 / bpm / 96.0;
        Op1fEffectBlock b;
        std::memset(&b, 0, sizeof b);
        b.period = static_cast<unsigned>(std::llround(frames96 * 262144.0));
        b.playing = 1;
        op1f_effect::Meta m;
        std::memset(&m, 0, sizeof m);
        opxy::Transport t;
        for (int n = 1; n <= 20000; ++n) {
            t = op1f_effect::Pack<FX_TYPE>::transport(&b, &m);
            const double exact = std::floor(n * 64.0 / (b.period / 262144.0));
            const double d = std::fabs(static_cast<double>(t.ticks96) - exact);
            if (d > worst_ticks) worst_ticks = d;
        }
        const double d = std::fabs(t.bpm_x10 - 10.0 * 44100.0 * 60.0 / 96.0 / (b.period / 262144.0));
        if (d > worst_bpm) worst_bpm = d;
    }
    CHECK(worst_bpm <= 1.0, "tempo off by %.2f tenths", worst_bpm);
    CHECK(worst_ticks <= 1.0, "96ths off by %.0f", worst_ticks);
    std::printf("transport: 20 to 300 BPM, tempo within %.2f tenths of a BPM, 96ths within %.0f over 20000 blocks\n", worst_bpm, worst_ticks);
}

// ---------------------------------------------------------------- 3. a scenario
struct Block {
    int knobs[4];      // page 1
    u32 page2[4];      // page 2's knob words
    u32 shift[4];      // the shift row's choices
    u32 mix;           // the send level 0..100
    u32 on, fresh, playing, period;
};

// What the test plays into the effect: a few tones, plucks and bursts of noise, the same every run.
struct Source {
    u32 seed = 12345u;
    double phase[3] = {0, 0, 0};
    double env = 0;
    int n = 0;
    i32 noise() { seed = seed * 1664525u + 1013904223u; return static_cast<i32>(seed) >> 3; }
    void block(i32* l, i32* r) {
        for (int k = 0; k < 64; ++k, ++n) {
            if (n % 11025 == 0) env = 1.0;                  // a pluck four times a second
            env *= 0.9997;
            const double f[3] = {110.0, 277.18, 659.25};
            double s = 0;
            for (int j = 0; j < 3; ++j) { phase[j] += f[j] / 44100.0; s += std::sin(6.283185307179586 * phase[j]) * (j ? 0.18 : 0.25); }
            s *= 0.3 + env;
            const bool burst = (n / 4410) % 7 == 3;          // a tenth of a second of noise now and then
            const double nz = burst ? noise() / 2147483648.0 * 0.6 : 0.0;
            l[k] = static_cast<i32>(std::max(-0.98, std::min(0.98, (s + nz) * 0.5)) * 2147483647.0);
            r[k] = static_cast<i32>(std::max(-0.98, std::min(0.98, (s * 0.8 - nz) * 0.5)) * 2147483647.0);
        }
    }
};

struct Totals { long long blocks = 0, samples = 0, skipped = 0; double loudest_skipped = 0, peak_wet = 0; } totals;

static void* aligned(size_t bytes) {
    void* p = nullptr;
    if (posix_memalign(&p, 64, bytes)) std::exit(2);
    std::memset(p, 0, bytes);
    return p;
}

static void run(const char* name, u32 place, const std::vector<Block>& blocks) {
    // the pack: its working memory, zeroed as the base hands it
    unsigned char* mem = static_cast<unsigned char*>(aligned(L::bytes));
    // the OP-XY: the effect's object and its send's scratch memory
    FX_NS::State* ref = static_cast<FX_NS::State*>(aligned(sizeof(FX_NS::State)));
    i32* ref_buffer = static_cast<i32*>(aligned(FX_TYPE::buffer_words * 4u));
    *ref = FX_NS::State();
    FX_NS::initialize(*ref);
    op1f_effect::Meta shadow;                                // the pack's transport count, kept for the OP-XY's side
    std::memset(&shadow, 0, sizeof shadow);

    Source src;
    const u32 i = op1f_effect::index_of(place);
    int differ = 0, skipped = 0;
    for (size_t n = 0; n < blocks.size(); ++n) {
        const Block& k = blocks[n];
        i32 in_l[64], in_r[64];
        src.block(in_l, in_r);
        for (u32 j = 0; j < 4; ++j) op1f_effect::Pack<FX_TYPE>::rows[i][op1f_effect::PAGE2 + j] = k.page2[j];
        for (u32 j = 0; j < 4; ++j) op1f_effect::Pack<FX_TYPE>::rows[i][op1f_effect::SHIFT + j] = k.shift[j];
        op1f_effect::Pack<FX_TYPE>::rows[i][op1f_effect::MIX] = k.mix;

        // ---- the pack
        i32 l[64], r[64];
        std::memcpy(l, in_l, sizeof l);
        std::memcpy(r, in_r, sizeof r);
        Op1fEffectBlock b;
        b.bytes = sizeof b; b.place = place; b.frames = 64; b.left = l; b.right = r; b.values = k.knobs;
        b.on = k.on; b.fresh = k.fresh; b.period = k.period; b.playing = k.playing; b.state = mem;
        const op1f_effect::Meta before = *reinterpret_cast<op1f_effect::Meta*>(mem + L::meta);
        op1f_effect::Pack<FX_TYPE>::process(&b);
        const bool pack_skipped = !k.fresh && !k.on && before.quiet >= op1f_effect::QUIET_BLOCKS;

        // ---- the OP-XY
        if (k.fresh) {
            FX_NS::initialize(*ref);
            shadow.quiet = 0; shadow.ticks = 0;
        }
        // The pack counts the tape's 96ths only in the blocks it runs; so does the OP-XY's side.
        op1f_effect::Meta skipped_shadow = shadow;
        const opxy::Transport t = op1f_effect::Pack<FX_TYPE>::transport(&b, pack_skipped ? &skipped_shadow : &shadow);
        (void)t;                                            // Lint takes none
        i32 words[12];
        for (u32 j = 0; j < 4; ++j) words[j] = opxy_page_word(k.knobs[j]);
        for (u32 j = 0; j < 4; ++j) words[4 + j] = opxy_page_word(static_cast<int>(k.page2[j]));
        {
            unsigned char counts[4];
            for (u32 j = 0; j < 4; ++j) counts[j] = FX_NS::fxdata::choices[j];
            u32 fields[4] = {k.shift[0], k.shift[1], k.shift[2], k.shift[3]};
            row::decode(row::encode(fields, counts, 4), counts, 4, fields);
            for (u32 j = 0; j < 4; ++j) words[8 + j] = row::midpoint(fields[j], counts[j]);
        }
        i32 wl[64], wr[64];
        for (int s = 0; s < 64; ++s) { wl[s] = k.on ? in_l[s] : 0; wr[s] = k.on ? in_r[s] : 0; }
        // The OP-XY's side runs its block unless the pack skipped it; in that case the block is run on a copy, so that
        // its return can be checked to be below the pack's threshold, and the OP-XY's side then goes on as the pack did.
        if (pack_skipped) {
            FX_NS::State* copy = static_cast<FX_NS::State*>(aligned(sizeof(FX_NS::State)));
            std::memcpy(copy, ref, sizeof(FX_NS::State));
            std::vector<i32> buffer_copy(ref_buffer, ref_buffer + FX_TYPE::buffer_words);
            opxy::Buffer bc{buffer_copy.data(), FX_TYPE::buffer_words};
#if FX_TRANSPORT
            FX_NS::process(*copy, bc, t, wl, wr, words);
#else
            FX_NS::process(*copy, bc, wl, wr, words);
#endif
            std::free(copy);
            const i32 level = opxy_level(k.mix);
            for (int s = 0; s < 64; ++s) {
                const double a = std::fabs(static_cast<double>(opxy::q31::multiply(wl[s], level))),
                             c = std::fabs(static_cast<double>(opxy::q31::multiply(wr[s], level)));
                totals.loudest_skipped = std::max(totals.loudest_skipped, std::max(a, c));
                CHECK(a <= 65536.0 && c <= 65536.0, "%s block %zu: skipped, but the OP-XY's return is %.0f", name, n, std::max(a, c));
                CHECK(l[s] == in_l[s] && r[s] == in_r[s], "%s block %zu: skipped, but the sound changed", name, n);
            }
            ++skipped;
            continue;
        }
        opxy::Buffer bb{ref_buffer, FX_TYPE::buffer_words};
#if FX_TRANSPORT
        FX_NS::process(*ref, bb, t, wl, wr, words);
#else
        FX_NS::process(*ref, bb, wl, wr, words);
#endif
        const i32* pack_wet = reinterpret_cast<const i32*>(mem + L::wet);
        const i32 level = opxy_level(k.mix);
        for (int s = 0; s < 64; ++s) {
            const i32 ol = opxy::q31::add(in_l[s], opxy::q31::multiply(wl[s], level));
            const i32 orr = opxy::q31::add(in_r[s], opxy::q31::multiply(wr[s], level));
            const bool same = pack_wet[s] == wl[s] && pack_wet[64 + s] == wr[s] && l[s] == ol && r[s] == orr;
            if (!same && differ < 3)
                std::printf("  %s block %zu sample %d: wet %d/%d against %d/%d, out %d/%d against %d/%d\n", name, n, s,
                            pack_wet[s], pack_wet[64 + s], wl[s], wr[s], l[s], r[s], ol, orr);
            differ += !same;
            totals.peak_wet = std::max(totals.peak_wet, std::fabs(static_cast<double>(wl[s])));
        }
        totals.samples += 64;
    }
    CHECK(differ == 0, "%s: %d samples differ", name, differ);
    totals.blocks += static_cast<long long>(blocks.size());
    totals.skipped += skipped;
    std::printf("  %-28s %5zu blocks, %4d skipped as a quiet tail: %s\n", name, blocks.size(), skipped, differ ? "DIFFERS" : "bit for bit");
    std::free(mem); std::free(ref); std::free(ref_buffer);
}

static u32 period_of(double bpm) { return static_cast<u32>(std::llround(44100.0 * 60.0 / bpm / 96.0 * 262144.0)); }

static Block preset_block(u32 p) {
    Block k;
    std::memset(&k, 0, sizeof k);
    for (u32 j = 0; j < 4; ++j) k.knobs[j] = FX_NS::fxdata::presets[p].page[j];
    for (u32 j = 0; j < 4; ++j) k.page2[j] = FX_NS::fxdata::presets[p].page[4 + j];
    for (u32 j = 0; j < 4; ++j) k.shift[j] = FX_NS::fxdata::shift_default[j];
    k.mix = 50; k.on = 1; k.playing = 1; k.period = period_of(120);
    return k;
}

int main() {
    check_words();
    check_transport();
    std::printf("process, the OP-XY's way against the pack's:\n");
    const u32 presets = FX_NS::fxdata::preset_count;
    // every preset, at two send levels, two tempos
    for (u32 p = 0; p < presets; ++p) {
        std::vector<Block> v(1500, preset_block(p));
        v[0].fresh = 1;
        for (size_t n = 750; n < v.size(); ++n) { v[n].mix = 100; v[n].period = period_of(93.5); }
        char name[64];
        std::snprintf(name, sizeof name, "preset %s", FX_NS::fxdata::presets[p].name);
        run(name, 0, v);
    }
    // every choice of each shift control
    for (u32 c = 0; c < 4; ++c) {
        std::vector<Block> v;
        for (u32 ch = 0; ch < FX_NS::fxdata::choices[c]; ++ch)
            for (int n = 0; n < 300; ++n) {
                Block k = preset_block(ch % presets);
                k.shift[c] = ch;
                k.fresh = v.empty();
                v.push_back(k);
            }
        char name[64];
        std::snprintf(name, sizeof name, "shift %s, each choice", FX_NS::fxdata::names[8 + c]);
        run(name, 3, v);
    }
    // every page control swept and jumped, the level moving, on the master and a drum sound
    {
        std::vector<Block> v;
        u32 seed = 777u;
        for (int n = 0; n < 4000; ++n) {
            Block k = preset_block(0);
            k.fresh = n == 0;
            for (u32 j = 0; j < 4; ++j) k.knobs[j] = static_cast<int>((n * (37 + 11 * j)) % 32768);
            for (u32 j = 0; j < 4; ++j) k.page2[j] = static_cast<u32>((n * (53 + 7 * j) + 9000 * j) % 32768);
            if (n % 97 == 0) { seed = seed * 1664525u + 1013904223u; k.knobs[seed % 4] = static_cast<int>(seed >> 17); }
            k.mix = static_cast<u32>(n / 40 % 101);
            k.playing = (n / 500) % 2;
            k.period = period_of(60 + (n / 200) * 9.7);
            v.push_back(k);
        }
        run("every control swept, master", op1f_effect::MASTER, v);
        run("every control swept, drum", 9, v);
    }
    // switched off and on: the tail rings out, then goes quiet; starting anew mid-way
    for (u32 p = 0; p < presets; ++p) {
        std::vector<Block> v;
        for (int n = 0; n < 4200; ++n) {
            Block k = preset_block(p);
            k.fresh = n == 0 || n == 3600;
            k.on = !(n >= 500 && n < 2600) && !(n >= 3000 && n < 3600);
            if (n >= 1500 && n < 2600) k.mix = 0;          // a send level of nothing: quiet at once
            v.push_back(k);
        }
        char name[64];
        std::snprintf(name, sizeof name, "off and on, %s", FX_NS::fxdata::presets[p].name);
        run(name, 1, v);
    }
    std::printf("%lld blocks, %lld samples compared, %lld blocks skipped as quiet tails (the OP-XY's return there at most "
                "%.0f of 65536); the loudest return %.1f dBFS\n",
                totals.blocks, totals.samples, totals.skipped, totals.loudest_skipped,
                20.0 * std::log10(std::max(1.0, totals.peak_wet) / 2147483648.0));
    if (failures) { std::printf("%d FAILURES\n", failures); return 1; }
    std::printf("parity: all bit for bit\n");
    return 0;
}

// bench.cpp - chroma's process, alone: its cycles a block per setting (Blackfin simulator) and a hash of every output
// sample (simulator and Mac), so two builds of fx.cpp can be held bit for bit against each other.
//
// Built by tests/cost/check.sh for the host (-DON_MAC: any C++ compiler), and for a Blackfin simulator with the packs' flags;
// Mac with clang (-DON_MAC). The same scenarios on both. Integer-only input: no library, no floats.
#include "src/core.h"

#ifdef ON_MAC
#include <cstdio>
#include <cstring>
static unsigned cycles_now() { return 0; }
static void out_s(const char* s) { std::fputs(s, stdout); }
static void out_u(unsigned v) { std::printf("%u", v); }
static void out_x(unsigned v) { std::printf("0x%08x", v); }
#else
namespace sio {
#include "simio.h"
}
static unsigned cycles_now() { return sio::sim_cycles(); }
static void out_s(const char* s) { sio::sim_puts(s); }
static void out_u(unsigned v) { sio::sim_putu(v); }
static void out_x(unsigned v) { sio::sim_puthex(v); }
#endif

using opxy::i32;
using opxy::u32;

static i32 g_buffer[chroma::kBufferWords] __attribute__((aligned(32)));
static chroma::State g_state;

static i32 page_word(i32 knob) {
    const u32 w = knob < 0 ? 0u : knob > 32767 ? 32767u : static_cast<u32>(knob);
    return static_cast<i32>(w * 65538u + (w >= 16384u ? 1u : 0u));
}
static i32 choice_word(u32 c, u32 count) {
    const u32 bucket = 0x7fffffffu / count;
    return static_cast<i32>((c >= count ? count - 1 : c) * bucket + bucket / 2);
}

// The input: three triangle tones under a pluck envelope four times a second, a burst of noise now and then, and a
// level that steps up twice (so the effect's working level falls, and its lines' Books are read).
struct Source {
    u32 seed = 12345u, ph[3] = {0, 0, 0}, n = 0;
    i32 env = 0;
    i32 noise() { seed = seed * 1664525u + 1013904223u; return static_cast<i32>(seed) >> 3; }
    static i32 tri(u32 p) { const i32 r = static_cast<i32>(p >> 1) - (1 << 30); return (r < 0 ? -r : r) * 2 - (1 << 30); }  // +-2^30
    void block(i32* l, i32* r) {
        static const u32 inc[3] = {10714896u, 26995019u, 64206600u};   // 110, 277.18, 659.25 Hz
        for (int k = 0; k < 64; ++k, ++n) {
            if (n % 11025 == 0) env = 1 << 30;
            env -= env >> 12;
            i32 s = (tri(ph[0] += inc[0]) >> 2) + (tri(ph[1] += inc[1]) >> 3) + (tri(ph[2] += inc[2]) >> 3);   // +-2^30
            s = (s >> 15) * (((1 << 28) + env) >> 16);   // about s x gain / 2^31, no 64-bit product
            const bool burst = (n / 4410) % 7 == 3;
            const i32 nz = burst ? noise() >> 1 : 0;
            const u32 stage = n < 30000 ? 3 : n < 60000 ? 2 : 1;   // louder twice
            l[k] = (s + nz) >> stage;
            r[k] = (s - (s >> 2) - nz) >> stage;
        }
    }
};

struct Config { const char* name; unsigned short page[8]; unsigned char shift[4]; unsigned blocks; unsigned char mode; };
// mode: 0 still (two knob moves), 1 every knob swept every block, 2 the shift row switching every 150 blocks and swept, 3 still with no tempo, 4 still after 800 blocks of silence, 5 the same at 173.7 BPM, stopped, 6 a level rising from a few bits (many falls), 7 and 8 silence with the default row (Cloud) for 5 or 60 blocks, then the row, 9 eight times louder, clipped at full scale
// shift indices: character warm drive fuzz howl swell off(5); movement vibe twin swirl trem pitch off(5);
// diffusion cloud dusk tape slice back off(5); texture tilt low high press cass worn radio off(7).
#define TOP {32767, 32767, 32767, 32767, 32767, 32767, 32767, 32767}
#define MID {32767, 32767, 32767, 32767, 16384, 16384, 16384, 32767}
static const Config configs[] = {
    {"floor (all off)", MID, {5, 5, 5, 7}, 600},
    {"char warm", MID, {0, 5, 5, 7}, 600},
    {"char drive", MID, {1, 5, 5, 7}, 600},
    {"char fuzz", MID, {2, 5, 5, 7}, 600},
    {"char howl", MID, {3, 5, 5, 7}, 600},
    {"char swell", MID, {4, 5, 5, 7}, 600},
    {"move vibe", MID, {5, 0, 5, 7}, 600},
    {"move twin", MID, {5, 1, 5, 7}, 600},
    {"move swirl", MID, {5, 2, 5, 7}, 600},
    {"move trem", MID, {5, 3, 5, 7}, 600},
    {"move pitch", MID, {5, 4, 5, 7}, 600},
    {"diff cloud", MID, {5, 5, 0, 7}, 1400},
    {"diff dusk", MID, {5, 5, 1, 7}, 1400},
    {"diff tape", MID, {5, 5, 2, 7}, 1400},
    {"diff slice", MID, {5, 5, 3, 7}, 1400},
    {"diff back", MID, {5, 5, 4, 7}, 1400},
    {"tex tilt", MID, {5, 5, 5, 0}, 600},
    {"tex low", MID, {5, 5, 5, 1}, 600},
    {"tex high", MID, {5, 5, 5, 2}, 600},
    {"tex press", MID, {5, 5, 5, 3}, 600},
    {"tex cass", MID, {5, 5, 5, 4}, 600},
    {"tex worn", MID, {5, 5, 5, 5}, 600},
    {"tex radio", MID, {5, 5, 5, 6}, 600},
    {"preset halo", {9830, 8192, 19660, 16384, 18022, 8192, 26214, 3277}, {0, 0, 0, 0}, 1400},
    {"preset aurora", {6553, 11468, 22937, 20316, 19660, 32767, 29490, 4915}, {0, 0, 0, 0}, 1400},
    {"preset static", {6553, 13107, 14745, 9830, 14745, 14745, 22937, 6553}, {0, 0, 0, 0}, 1400},
    {"heavy drive-swirl-back-cass", TOP, {1, 2, 4, 4}, 1400},
    {"heavy howl-vibe-cloud-press", TOP, {3, 0, 0, 3}, 1400},
    {"heavy howl-swirl-back-press", TOP, {3, 2, 4, 3}, 1400},
    {"heavy fuzz-pitch-slice-radio", TOP, {2, 4, 3, 6}, 1400},
    {"heavy warm-twin-tape-worn", TOP, {0, 1, 2, 5}, 1400},
    {"heavy swell-trem-dusk-cass", MID, {4, 3, 1, 4}, 1400},
    {"sweep char warm", MID, {0, 5, 5, 7}, 700, 1},
    {"sweep char drive", MID, {1, 5, 5, 7}, 700, 1},
    {"sweep char fuzz", MID, {2, 5, 5, 7}, 700, 1},
    {"sweep char howl", MID, {3, 5, 5, 7}, 700, 1},
    {"sweep char swell", MID, {4, 5, 5, 7}, 700, 1},
    {"sweep move vibe", MID, {5, 0, 5, 7}, 700, 1},
    {"sweep move twin", MID, {5, 1, 5, 7}, 700, 1},
    {"sweep move swirl", MID, {5, 2, 5, 7}, 700, 1},
    {"sweep move trem", MID, {5, 3, 5, 7}, 700, 1},
    {"sweep move pitch", MID, {5, 4, 5, 7}, 700, 1},
    {"sweep diff cloud", MID, {5, 5, 0, 7}, 1200, 1},
    {"sweep diff dusk", MID, {5, 5, 1, 7}, 1200, 1},
    {"sweep diff tape", MID, {5, 5, 2, 7}, 1200, 1},
    {"sweep diff slice", MID, {5, 5, 3, 7}, 1200, 1},
    {"sweep diff back", MID, {5, 5, 4, 7}, 1200, 1},
    {"sweep tex tilt", MID, {5, 5, 5, 0}, 700, 1},
    {"sweep tex low", MID, {5, 5, 5, 1}, 700, 1},
    {"sweep tex high", MID, {5, 5, 5, 2}, 700, 1},
    {"sweep tex press", MID, {5, 5, 5, 3}, 700, 1},
    {"sweep tex cass", MID, {5, 5, 5, 4}, 700, 1},
    {"sweep tex worn", MID, {5, 5, 5, 5}, 700, 1},
    {"sweep tex radio", MID, {5, 5, 5, 6}, 700, 1},
    {"switching shift row", TOP, {0, 0, 0, 0}, 3000, 2},
    {"no tempo dusk-back", TOP, {1, 1, 1, 4}, 900, 3},
    {"no tempo tape", TOP, {1, 1, 2, 4}, 900, 3},
    {"no tempo back", TOP, {1, 1, 4, 4}, 900, 3},
    {"silent start drive-swirl-back-cass", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {1, 2, 4, 4}, 1600, 4},
    {"silent start swell-trem-cloud-low", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {4, 3, 0, 1}, 1600, 4},
    {"silent start fuzz-pitch-slice-radio", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {2, 4, 3, 6}, 1600, 4},
    {"silent 173.7 drive-swirl-back-cass", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {1, 2, 4, 4}, 2400, 5},
    {"rising drive-swirl-back-cass", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {1, 2, 4, 4}, 2400, 6},
    {"rising swell-trem-cloud-low", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {4, 3, 0, 1}, 2400, 6},
    {"rising fuzz-pitch-slice-radio", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {2, 4, 3, 6}, 2400, 6},
    {"rising warm-twin-dusk-press", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {0, 1, 1, 3}, 2400, 6},
    {"rising howl-vibe-tape-worn", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {3, 0, 2, 5}, 2400, 6},
    {"from cloud at 5 to drive-swirl-back-cass", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {1, 2, 4, 4}, 1600, 7},
    {"from cloud at 60 to drive-swirl-back-cass", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {1, 2, 4, 4}, 1600, 8},
    {"from cloud at 5 to warm-twin-dusk-press", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {0, 1, 1, 3}, 1600, 7},
    {"from cloud at 60 to fuzz-pitch-slice-radio", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {2, 4, 3, 6}, 1600, 8},
    {"loud drive-swirl-back-cass", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {1, 2, 4, 4}, 1600, 9},
    {"loud fuzz-pitch-slice-radio", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {2, 4, 3, 6}, 1600, 9},
    {"loud warm-twin-dusk-press", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {0, 1, 1, 3}, 1600, 9},
    {"loud howl-vibe-tape-worn", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {3, 0, 2, 5}, 1600, 9},
    {"silent 173.7 swell-trem-cloud-low", {29490, 29490, 29490, 29490, 26214, 22937, 26214, 13107}, {4, 3, 0, 1}, 2400, 5},
};

int main() {
    // Leftovers in the buffer, as working memory handed back and taken again holds: a right build never reads them.
    u32 junk = 99u;
    for (u32 i = 0; i < chroma::kBufferWords; ++i) { junk = junk * 1664525u + 1013904223u; g_buffer[i] = static_cast<i32>(junk); }
    u32 all = 2166136261u;
    for (unsigned c = 0; c < sizeof configs / sizeof configs[0]; ++c) {
        const Config& cf = configs[c];
#ifdef ONLY
#define ONLY_QUOTE(x) #x
#define ONLY_TEXT(x) ONLY_QUOTE(x)
        {   // -DONLY='"word"': only the settings whose name holds it (a quicker look while working)
            const char* w = ONLY_TEXT(ONLY);
            bool hit = false;
            for (const char* n = cf.name; *n && !hit; ++n) {
                u32 k = 0;
                while (w[k] && (n[k] == w[k] || (w[k] == '_' && n[k] == ' '))) ++k;
                hit = !w[k];
            }
            if (!hit) continue;
        }
#endif
        g_state = chroma::State();
        chroma::initialize(g_state);
        i32 words[12];
        for (u32 k = 0; k < 8; ++k) words[k] = page_word(cf.page[k]);
        static const u32 counts[4] = {6, 6, 6, 8};
        for (u32 k = 0; k < 4; ++k) words[8 + k] = choice_word(cf.mode == 7 || cf.mode == 8 ? 0 : cf.shift[k], counts[k]);
        Source src;
        opxy::Transport t;
        t.bpm_x10 = cf.mode == 3 ? 0 : cf.mode == 5 ? 1737 : 1200; t.playing = cf.mode != 3 && cf.mode != 5; t.ticks96 = 0;
        opxy::Buffer b;
        b.words = g_buffer;
        b.count = chroma::kBufferWords;
        u32 hash = 2166136261u, sum = 0, most = 0, steady_sum = 0, steady_most = 0, steady_n = 0;
        for (unsigned n = 0; n < cf.blocks; ++n) {
            i32 l[64], r[64];
            src.block(l, r);
            if ((cf.mode == 7 && n == 5) || (cf.mode == 8 && n == 60))   // modes 7, 8: the defaults (Cloud) first, then the row, 9 eight times louder, clipped at full scale
                for (u32 k = 0; k < 4; ++k) words[8 + k] = choice_word(cf.shift[k], counts[k]);
            if ((cf.mode == 7 || cf.mode == 8) && n < 800)
                for (int k = 0; k < 64; ++k) l[k] = r[k] = 0;
            if (cf.mode == 9)   // mode 9: full scale, clipped, as a hot bus
                for (int k = 0; k < 64; ++k) {
                    const long long a = static_cast<long long>(l[k]) * 8, b = static_cast<long long>(r[k]) * 8;
                    l[k] = a > 2147483647LL ? 2147483647 : a < -2147483648LL ? -2147483647 - 1 : static_cast<i32>(a);
                    r[k] = b > 2147483647LL ? 2147483647 : b < -2147483648LL ? -2147483647 - 1 : static_cast<i32>(b);
                }
            if (cf.mode == 6) {   // mode 6: a level from a few bits rising a bit each 40 blocks: the working level falls many times
                const u32 down = n / 40 < 27 ? 27 - n / 40 : 0;
                for (int k = 0; k < 64; ++k) { l[k] >>= down; r[k] >>= down; }
            }
            if ((cf.mode == 4 || cf.mode == 5) && n < 800)
                for (int k = 0; k < 64; ++k) l[k] = r[k] = 0;   // mode 4: a second of silence first, as a unit's start
            // a knob turned now and then, as a player does
            if (cf.mode != 1 && n == cf.blocks / 3) words[0] = page_word(cf.page[0] / 2);
            if (cf.mode != 1 && n == cf.blocks / 2) words[6] = page_word(cf.page[6] / 3);
            if (cf.mode == 1 || cf.mode == 2)
                for (u32 k = 0; k < 8; ++k) {
                    u32 v = (n * (37u + 11u * k) + 9000u * k) & 65535u;
                    words[k] = page_word(static_cast<i32>(v < 32768u ? v : 65535u - v));
                }
            if (cf.mode == 2 && n % 150 == 0) {
                const u32 step = n / 150;
                for (u32 k = 0; k < 4; ++k) words[8 + k] = choice_word((step * (k + 1) + k) % counts[k], counts[k]);
            }
            const u32 t0 = cycles_now();
            chroma::process(g_state, b, t, l, r, words);
            const u32 took = cycles_now() - t0;
            t.ticks96 += 2;
            sum += took;
            if (took > most) most = took;
            if (n >= cf.blocks / 2) { steady_sum += took; ++steady_n; if (took > steady_most) steady_most = took; }
#ifdef TRACE
            out_u(n); out_s(" "); out_u(took); out_s("\n");   // -DTRACE: every block's cycles
#endif
            for (int k = 0; k < 64; ++k) {
                hash = (hash ^ static_cast<u32>(l[k])) * 16777619u;
                hash = (hash ^ static_cast<u32>(r[k])) * 16777619u;
            }
        }
        all = (all ^ hash) * 16777619u;
        out_s(cf.name);
        out_s("\thash ");
        out_x(hash);
#ifndef ON_MAC
        // means without a division: sums over 2^k blocks are not exact, so shift by the nearest power and say so
        u32 m = 0, s = 0, nn = cf.blocks, sn = steady_n;
        { u32 q = 0; u32 acc = sum; while (acc >= nn) { acc -= nn; ++q; } m = q; }
        { u32 q = 0; u32 acc = steady_sum; while (acc >= sn) { acc -= sn; ++q; } s = q; }
        out_s("\tmean ");
        out_u(m);
        out_s("\tmost ");
        out_u(most);
        out_s("\tsteady_mean ");
        out_u(s);
        out_s("\tsteady_most ");
        out_u(steady_most);
#endif
        out_s("\n");
    }
    out_s("ALL ");
    out_x(all);
    out_s("\n");
    return 0;
}

#include "core.h"
#include "tables.h"
#include <opxy/q31.hpp>

// Chroma: a stereo console of four modules, after Hologram's Chroma Console.
// Each module runs one of its effects, or none. The modules run in blocks,
// one after another, and each one that can makes a mono source wider: most voices
// on the OP-XY reach a send in the centre, so left and right are told apart inside.
namespace chroma {
namespace {
using opxy::i32;
using opxy::u32;
const unsigned kN = opxy::block_frames;
const i32 kMaximum = opxy::q31::maximum, kMinimum = -kMaximum - 1;
const i32 kUnit = kMaximum, kHalf = 1073741824, kQuarter = 536870912;

// The controls, then the shift row's four choices of effect.
enum { kCharacterAmount, kMovementAmount, kDiffusionAmount, kTextureAmount, kTilt, kRate, kTime, kDrift };
enum { kCharacterChoice = 8, kMovementChoice, kDiffusionChoice, kTextureChoice };
enum Modules { kCharacter, kMovement, kDiffusion, kTexture };
// A new project starts on each list's first choice: warm, vibe, cloud, tilt. Off comes last.
enum { kWarm = 1, kDrive, kFuzz, kHowl, kSwell };
enum { kVibe = 1, kTwin, kSwirl, kTrem, kPitch };
enum { kCloud = 1, kDusk, kTape, kSlice, kBack };
enum { kBalance = 1, kLowPass, kHighPass, kPress, kCass, kWorn, kRadio };
const u32 kChoices[4] = {6, 6, 6, 8};
const u32 kFrames[4] = {0, kMoveFrames, kDiffuseFrames, kTextureFrames};
// Each module's line in the buffer, its index into Memory::write.
enum { kMoveLine, kDiffuseLine, kTextureLine };
const u32 kClearChunk = 8192;  // a start waits a block for each 8,192 frames of its line, as when it cleared them
const u32 kLineFrames[3] = {kMoveFrames, kDiffuseFrames, kTextureFrames};
// Cloud's reads reach at most 5,280 steps into their lines (3300 at size 1.6),
// so after this many steps every word they can read has been written.
const u32 kCloudSteps = 8192;
// Each of Cloud's twelve lines' place in its ring (the first word it writes, falling), and how many steps its words
// stay its own before the next line's writes reach them.
const u32 kCloudFirst[12] = {0, 170, 300, 760, 1100, 1970, 7300, 9450, 13900, 15100, 20110, 23270};
const u32 kCloudGap[12] = {170, 130, 460, 340, 870, 5330, 2150, 4450, 1200, 5010, 3160, 32768 - 23270};
// Cloud's reads reach at most 27,020 words into its ring (its last line's start
// and length at size 1.6).
static_assert(kDiffuseFrames / kClearChunk == 8, "a diffusion effect waits eight blocks, as when it cleared an eighth of its line a block");
const u32 kFadeStep = 1u << 27;  // a module's start: eight blocks to fill its line, then eight of fade, about 12 ms each

i32 add(i32 a, i32 b) { return opxy::q31::add(a, b); }  // saturating
// Saturating, as add. -b would overflow at full negative scale, and flip the difference's sign.
// add(add(a, ~b), 1) is the saturated a - b, held at -1 + 2^-31 at its foot: one subtraction and a max, the same word.
i32 sub(i32 a, i32 b) {
    const i32 d = opxy::q31::subtract(a, b);
    return d > kMinimum + 1 ? d : kMinimum + 1;
}
i32 mul(i32 a, i32 b) { return opxy::q31::multiply(a, b); }
i32 control(i32 word) { return word < 0 ? 0 : word; }
u32 choice(i32 word, u32 count) { return ((static_cast<u32>(control(word)) >> 16) * count) >> 15; }

// A gain up to 64, in Q12, and the input beyond which it saturates, found once
// a block so no sample divides.
struct Gain {
    i32 q12, limit;
    void set(i32 gain) {
        q12 = gain > 0 ? gain : 1;
        limit = kMaximum / q12;
    }
    i32 apply(i32 x) const {
        const i32 high = x >> 12, low = x & 4095;
        if (high > limit) return kMaximum;
        if (high < -limit) return kMinimum;
        return add(high * q12, (low * q12) >> 12);
    }
    // apply for a gain under one (q12 below 4096), as the loops' feedback is: it never saturates, and its
    // high * q12 + (low * q12 >> 12) is floor(x q12 / 2^12), which is one truncating multiply by q12 << 19.
    i32 under_one(i32 x) const { return mul(x, q12 << 19); }
};
// A smooth clip: 1.5u - 0.5u^3, unity at full scale (and 1.5 near zero).
i32 soft(i32 u) {
    const i32 cube = mul(mul(u, u), u);
    return add(add(u, u >> 1), -(cube >> 1));
}
// The same curve at unity gain near zero, flattening at two thirds of full scale.
i32 limit(i32 u) { return mul(soft(u), 1431655765); }
// A cheaper clip, one multiply: unity near zero, half at full scale.
// ~u for the size: -u overflows at full negative scale, and the result would flip to positive.
i32 gentle(i32 u) { return u - (mul(u, u < 0 ? ~u : u) >> 1); }
// x moved toward y by w, 0..1. By halves: a full difference is twice what a word
// holds, and clipped it would let x through in bursts wherever x and y swing apart.
i32 blend(i32 x, i32 y, i32 w) {
    const i32 half = mul(w, (y >> 1) - (x >> 1));
    return add(add(x, half), half);
}
// A 33-point curve at a control's value, interpolated.
template <class T> T curve(const T (&table)[33], i32 value) {
    const u32 at = static_cast<u32>(control(value)) >> 26, part = (static_cast<u32>(control(value)) >> 18) & 0xff;
    if (at >= 32) return table[32];
    const i32 low = static_cast<i32>(table[at]), high = static_cast<i32>(table[at + 1]);
    return static_cast<T>(low + ((high - low) >> 8) * static_cast<i32>(part));
}
// A saturation curve at an input of -1..1, interpolated between its 129 points.
i32 shaped(const i32 (&table)[129], i32 u) {
    const u32 at = (static_cast<u32>(u) + 0x80000000u) >> 8;  // 0..2^24
    const u32 index = at >> 17, part = (at >> 9) & 0xff;
    const i32 low = table[index], high = table[index + (index < 128)];
    return low + ((high >> 8) - (low >> 8)) * static_cast<i32>(part);
}
// A near-sine at a phase, -1..1.
i32 wave(u32 phase) {
    const i32 ramp = static_cast<i32>(phase >> 1) - (1 << 30);  // -0.5..0.5
    u32 size = static_cast<u32>(ramp < 0 ? -ramp : ramp);
    if (size > (1u << 30) - 1) size = (1u << 30) - 1;
    return soft(static_cast<i32>(size * 4 - 0x80000000u));
}
// The two samples of a frame, packed in a word, left high.
i32 pack(i32 l, i32 r) { return static_cast<i32>((static_cast<u32>(l) & 0xffff0000u) | (static_cast<u32>(r) >> 16)); }
// A triangle window: 0 at phase 0, 1 at the middle, 0 again.
i32 window(u32 phase) { return static_cast<i32>(phase < 0x80000000u ? phase : ~phase); }

// A frame's two samples, as 16-bit values: the left in the word's high half, the right in its low.
i32 high16(i32 word) { return static_cast<opxy::i16>(static_cast<u32>(word) >> 16); }
i32 low16(i32 word) { return static_cast<opxy::i16>(word); }
// A line, read as it is: every frame a block's reads can reach was readied first (Box::ready), so it holds what the
// Book says it reads.
struct Reader {
    const i32* line;
    u32 mask;
    i32 at(i32 sample, u32, u32) const { return sample; }
    // The line `delay` (Q8 frames) back from `write`, interpolated, with `count` frames written. In 16-bit samples
    // and a Q8 part, as the high half of each frame shifted down 8 and weighed: the same word, without its 32-bit
    // products.
    i32 tap_left(u32 write, u32 delay, u32 count) const {
        const u32 back = write - (delay >> 8), p0 = back & mask, p1 = (back - 1) & mask;
        const i32 part = static_cast<i32>(delay & 255);
        const i32 a = at(high16(line[p0]), p0, count), b = at(high16(line[p1]), p1, count);
        return (a * (256 - part) + b * part) * 256;
    }
    i32 tap_right(u32 write, u32 delay, u32 count) const {
        const u32 back = write - (delay >> 8), p0 = back & mask, p1 = (back - 1) & mask;
        const i32 part = static_cast<i32>(delay & 255);
        const i32 a = at(low16(line[p0]), p0, count), b = at(low16(line[p1]), p1, count);
        return (a * (256 - part) + b * part) * 256;
    }
    // tap_left and tap_right at one delay, from one read of its two frames.
    void tap_both(u32 write, u32 delay, u32 count, i32& left, i32& right) const {
        const u32 back = write - (delay >> 8), p0 = back & mask, p1 = (back - 1) & mask;
        const i32 part = static_cast<i32>(delay & 255), rest = 256 - part;
        const i32 w0 = line[p0], w1 = line[p1];
        left = (at(high16(w0), p0, count) * rest + at(high16(w1), p1, count) * part) * 256;
        right = (at(low16(w0), p0, count) * rest + at(low16(w1), p1, count) * part) * 256;
    }
};
// Cloud's ring, where a word `off` steps into its line was written that many steps ago, and `count` steps have run,
// this one included: read as it is, as a line is (Reader).
struct Ring {
    i32* ring;
    i32 get(u32 index, u32, u32) const { return ring[index & 32767]; }
};
// The most a ramp from `from` by `step` a frame reaches over a block, and the least.
i32 most(i32 from, i32 step) { return step > 0 ? from + step * static_cast<i32>(opxy::block_frames) : from; }
i32 least(i32 from, i32 step) { return step > 0 ? from : from + step * static_cast<i32>(opxy::block_frames); }

// A Schroeder all-pass in a ring of words, its line starting `first` on from the write point.
i32 ring_pass(const Ring& r, u32 first, u32 delay, i32 gain, i32 value, u32 count) {
    const u32 mask = 32767;
    const i32 d = r.get(first + delay, delay, count);
    const i32 fed = add(value, mul(gain, d));
    r.ring[first & mask] = fed;
    return sub(d, mul(gain, fed));
}

// What Cloud works with for a block.
struct Tank {
    u32 length[12];
    i32 decay, damp, wet_level, sway0, sway1;
};

#if defined(__bfin__)
// Back's frames read raw, in hand-written assembly (back_raw.s): the same words as back_frames.
struct BackRaw {
    i32* words;
    i32* l;
    i32* r;
    u32 w, inc;
    i32 run, amount, last0, last1;
    u32 head[8];  // each head's phase and delay
    i32 feedback, limit, floor;
    u32 mask;
};
static_assert(sizeof(BackRaw) == 84, "back_raw.s's offsets");
extern "C" void chroma_back_raw(BackRaw* a);
// Dusk's and Tape's frames read raw (echo_raw.s): the same words as echo_frames.
struct EchoRaw {
    i32* words;
    i32* l;
    i32* r;
    u32 w;
    i32 d[2], step[2], low[2], high[2];
    i32 dark, low_cut, feedback, limit, floor;
    u32 mask;
    i32 grit, wet, scratch[2];
};
static_assert(sizeof(EchoRaw) == 88, "echo_raw.s's offsets");
extern "C" void chroma_echo_raw(EchoRaw* a);
// Slice's frames read raw (slice_raw.s), up to a frame where a head starts a new slice: slice_frames's words.
struct SliceRaw {
    i32* words;
    i32* l;
    i32* r;
    Head* heads;
    u32* write;
    u32 inc;
    i32 bend, top, feedback, limit, floor;
    u32 mask;
    i32 wet;
    u32 count;
    i32 scratch[2];
};
static_assert(sizeof(SliceRaw) == 64 && sizeof(Head) == 20, "slice_raw.s's offsets");
extern "C" u32 chroma_slice_raw(SliceRaw* a);
// Cloud's steps read raw (cloud_raw.s): the same words as cloud_steps. off[] holds each ring access's place from
// `at`, in the order cloud_raw.s makes them.
struct CloudRaw {
    i32* words;
    i32* l;
    i32* r;
    u32 at;
    u32 off[32];
    i32 gain_in, damp, decay, k[4], wet, mix, read[4], floor;
    u32 mask;
    i32 pass[2], in[2], back[2], low[2], last[2], now[2], x[2];
};
static_assert(sizeof(CloudRaw) == 260, "cloud_raw.s's offsets");
extern "C" void chroma_cloud_raw(CloudRaw* a);
// The driven stage's channel (stage_raw.s): the same words as stage's loop.
struct StageRaw {
    i32* x;
    const i32* table;
    i32 drive_q12, drive_limit, makeup_q12, makeup_limit, loss, wet, post, in, held, floor, top, bottom, pole;
};
static_assert(sizeof(StageRaw) == 60, "stage_raw.s's offsets");
extern "C" void chroma_stage_raw(StageRaw* a);
// Cass's frames read raw (cass_raw.s): the same words as cass_frames.
struct CassRaw {
    i32* words;
    i32* l;
    i32* r;
    u32 w;
    i32 d[2], step[2], bump[2], loss[2];
    u32 noise, drop[2];
    i32 drive_q12, drive_limit, loss_pole, hiss_shift, floor, top, bottom;
    u32 mask;
    i32 bump_pole, scratch[2];
};
static_assert(sizeof(CassRaw) == 104, "cass_raw.s's offsets");
extern "C" void chroma_cass_raw(CassRaw* a);
// Pitch's frames read raw (pitch_raw.s): the same words as pitch_frames.
struct PitchRaw {
    i32* words;
    i32* l;
    i32* r;
    u32 w, phase[2], inc[2], keep;
    i32 round, mix;
    u32 mask;
    i32 scratch[3];
};
static_assert(sizeof(PitchRaw) == 60, "pitch_raw.s's offsets");
extern "C" void chroma_pitch_raw(PitchRaw* a);
// Howl's channel (howl_raw.s): the same words as howl's loop.
struct HowlRaw {
    i32* x;
    i32 drive_q12, drive_limit, f, q, level, wet, band, low, floor, top, bottom;
};
static_assert(sizeof(HowlRaw) == 48, "howl_raw.s's offsets");
extern "C" void chroma_howl_raw(HowlRaw* a);
// Swirl's block (swirl_raw.s): the same words as swirl's loop.
struct SwirlRaw {
    i32* l;
    i32* r;
    i32* state;
    i32 k, step, back, part, fed;
    u32 count;
    i32 floor;
};
static_assert(sizeof(SwirlRaw) == 40, "swirl_raw.s's offsets");
extern "C" void chroma_swirl_raw(SwirlRaw* a);
// process's output loop, a channel (out_raw.s): the same words.
struct OutRaw {
    i32* x;
    u32 lift;
    i32 two_thirds, top, bottom;
};
static_assert(sizeof(OutRaw) == 20, "out_raw.s's offsets");
extern "C" void chroma_out_raw(OutRaw* a);
#endif

// Whether line k (line 1 Cloud's ring when Cloud plays) is settled: no fall held, and full. Then every frame a read can
// reach was written at the line's level now, and every block's note already says so: a line becomes settled only a
// whole line's length of blocks, each noted, after its start or its last fall. So a settled line's blocks need no note.
bool settled(const Memory& m, u32 k) {
    const bool cloud = k == kDiffuseLine && m.module[kDiffusion].playing == kCloud;
    return !m.book[k].falls && m.book[k].written >= (cloud ? kCloudSteps : kLineFrames[k]);
}
void fill_with(opxy::u32* level, u32 words, u32 value) {
    for (u32 i = 0; i < words; ++i) level[i] = value * 0x01010101u;
}

struct Box {
    State& s;
    Memory& m;
    i32* line[3];
    i32* l;
    i32* r;
    const i32* c;
    u32 bpm_x10;
    bool clearing;

    u32 random() {
        s.noise = s.noise * 1664525u + 1013904223u;
        return s.noise >> 7;  // the generator's low bits are its worst
    }
    i32 noise() {
        s.noise = s.noise * 1664525u + 1013904223u;
        return static_cast<i32>(s.noise);
    }
    // A wander's value, -1..1, moving to a new place every `every` blocks or so.
    i32 wander(u32 k, u32 every) {
        Wander& w = m.wander[k];
        if (w.left == 0) {
            const i32 next = noise();
            w.left = every / 2 + random() % every + 1;
            w.step = (next >> 8) / static_cast<i32>(w.left) * 128 - (w.at >> 8) / static_cast<i32>(w.left) * 128;
        }
        --w.left;
        w.at = add(w.at, w.step);
        return w.at;
    }
    u32 lfo(u32 k, u32 step) { return m.lfo[k] += step; }

    // Whether line k is Cloud's ring now, and how far it has run: frames written, or Cloud's steps.
    bool ringed(u32 k) const { return k == kDiffuseLine && m.module[kDiffusion].playing == kCloud; }
    u32 line_count(u32 k) const { return ringed(k) ? 0u - m.cloud_at : m.write[k]; }
    opxy::u8* levels(u32 k) {
        return reinterpret_cast<opxy::u8*>(k == kMoveLine ? m.move_level : k == kDiffuseLine ? m.diffuse_level : m.texture_level);
    }
    // Cloud's block s, line j: its level at cloud_levels()[(s & (kCloudBlocks - 1)) * 16 + j].
    opxy::u8* cloud_levels() { return reinterpret_cast<opxy::u8*>(m.cloud_level); }
    // How many frames (Cloud: steps) back from line k's count every frame stands at the level now: those written
    // since the last fall the Book holds; with none, all of them once the line is full (`whole`), else those written.
    u32 clean(u32 k, u32 whole) const {
        const Book& book = m.book[k];
        if (book.falls) return line_count(k) - book.at[book.falls - 1];
        return book.written >= whole ? 0xffffffffu : line_count(k);
    }

    // Brings line k's frames `near` to `far` frames back from this block's first to the line's level now (Memory's
    // note says why): a block of 64 frames at a time, each block once a fall. Never this block's own frames, nor any
    // past the line's length.
    void ready(u32 k, i32 near, i32 far) {
        const u32 whole = kLineFrames[k], fine = clean(k, whole);
        if (near < 1) near = 1;
        if (static_cast<u32>(near) <= fine) near = fine >= whole ? static_cast<i32>(whole) + 1 : static_cast<i32>(fine) + 1;
        if (far > static_cast<i32>(whole)) far = static_cast<i32>(whole);
        if (near > far) return;
        const u32 top = m.write[k] >> 6, slots = whole / 64 - 1, now = m.level[k];
        opxy::u8* level = levels(k);
        const u32 last = top - ((static_cast<u32>(near) + 63) >> 6);
        for (u32 s = top - ((static_cast<u32>(far) + 63) >> 6);; ++s) {
            opxy::u8& at = level[s & slots];
            if (at != now) {
                lower_frames(line[k] + ((s << 6) & (whole - 1)), at == kNever ? 32 : now - at);
                at = static_cast<opxy::u8>(now);
            }
            if (s == last) break;
        }
    }
    // A block's 64 frames, each sample shifted down `by` bits, as a read through the Book takes it; past 31, zeroed.
    // A word's high half shifted down is the word shifted down with its low half cleared.
    static void lower_frames(i32* f, u32 by) {
        if (by >= 32) {
            for (u32 i = 0; i < 64; ++i) f[i] = 0;
            return;
        }
        for (u32 i = 0; i < 64; ++i) {
            const i32 w = f[i];
            f[i] = static_cast<i32>((static_cast<u32>(w >> by) & 0xffff0000u) | (static_cast<u32>(static_cast<opxy::i16>(w) >> by) & 0xffffu));
        }
    }
    // Readies what taps `near` to `far` frames long read on line k this block: two frames a tap, at each frame of the
    // block. `late` if a frame's taps are read before it is written: then a tap under a frame long reaches the oldest
    // frame (Reader's age), as one shorter than none does either way.
    void ready_taps(u32 k, i32 near, i32 far, bool late) {
        ready(k, near - 63, far + 1);
        if (near < (late ? 1 : 0)) ready(k, static_cast<i32>(kLineFrames[k]) + near - 64, static_cast<i32>(kLineFrames[k]));
    }
    // Readies a tap whose delay (Q8 frames) runs between a and b this block.
    void ready_span(u32 k, i32 a, i32 b, bool late) {
        if (a > b) {
            const i32 t = a;
            a = b;
            b = t;
        }
        ready_taps(k, a >> 8, b >> 8, late);
    }
    // Readies `taps` delays (Q8 frames) that ramp from `from` by `step` a frame.
    void ready_ramps(u32 k, const i32* from, const i32* step, u32 taps, bool late) {
        for (u32 t = 0; t < taps; ++t) ready_span(k, least(from[t], step[t]), most(from[t], step[t]), late);
    }
    // Readies Cloud's line j for its reads `off` steps back at each step of this block: its words `off` - 31 to `off`
    // steps back from the block's first (`count`), as far as they are still its line's (the next line's writes overtake
    // the rest); those `fine` steps back or nearer stand at the level now already.
    void ready_cloud(u32 j, u32 off, u32 count, u32 fine) {
        const u32 gap = kCloudGap[j], now = m.level[kDiffuseLine];
        u32 near = off > 31 ? off - 31 : 1, far = off > gap ? gap : off;
        if (near <= fine) near = fine + 1;
        if (near > far) return;
        const u32 top = count >> 5, last = top - ((near + 31) >> 5);
        opxy::u8* level = cloud_levels() + j;
        i32* const words = line[kDiffuseLine];
        for (u32 s = top - ((far + 31) >> 5);; ++s) {
            opxy::u8& at = level[(s & (kCloudBlocks - 1)) * 16];
            if (at != now) {
                // Step 32s + i's word is at kCloudFirst[j] - 32s - i - 1; steps before count - gap are the next line's.
                const u32 base = kCloudFirst[j] - (s << 5) - 1;
                const i32 dead = static_cast<i32>(count - gap - (s << 5));
                const u32 from = dead <= 0 ? 0 : dead >= 32 ? 32 : static_cast<u32>(dead);
                if (at == kNever) {
                    for (u32 i = from; i < 32; ++i) words[(base - i) & 32767] = 0;
                } else {
                    const u32 by = now - at;
                    if (by >= 32)
                        for (u32 i = from; i < 32; ++i) words[(base - i) & 32767] = 0;
                    else
                        for (u32 i = from; i < 32; ++i) words[(base - i) & 32767] >>= by;
                }
                at = static_cast<opxy::u8>(now);
            }
            if (s == last) break;
        }
    }
    // Notes the level of the block line k has just written, from `before`; a settled line's need no note.
    void stamp(u32 k, u32 before) {
        if (line_count(k) == before || settled(m, k)) return;
        const opxy::u8 now = static_cast<opxy::u8>(m.level[k]);
        if (ringed(k)) {
            opxy::u8* level = cloud_levels() + ((before >> 5) & (kCloudBlocks - 1)) * 16;
            for (u32 j = 0; j < 12; ++j) level[j] = now;
        } else
            levels(k)[(before >> 6) & (kLineFrames[k] / 64 - 1)] = now;
    }
    // Whether a phase from `phase` by `inc` a frame wraps in a block.
    static bool wraps(u32 phase, u32 inc) { return inc >= (1u << 26) || 0xffffffffu - phase < inc * 64; }

    // A delay's length from Time: the next note length below it at the tempo, or free.
    u32 note_delay(i32 time, u32 most) const {
        if (!bpm_x10) {
            const u32 free_delay = static_cast<u32>(curve(kFreeDelay, time));
            return free_delay < most ? free_delay : most;
        }
        const u32 frames = 26460000u / bpm_x10 * opxy::division_sixteenths[opxy::division(time)] / 16;
        u32 delay = frames << 8;
        while (delay > most) delay >>= 1;
        return delay;
    }

    // --- Character: tone, then what the stage does with it. ---

    // Left and right split at about 700 Hz; lows and highs tilt against each other.
    void tilted() {
        const i32 t = mul(control(c[kTilt]) - kHalf, 1503238553) << 1;  // -0.7..0.7
        Audio& a = m.audio;
        i32* channel[2] = {l, r};
        for (u32 ch = 0; ch < 2; ++ch) {
            i32* x = channel[ch];
            i32 split = a.split[ch];
            for (u32 i = 0; i < kN; ++i) {
                split = add(split, mul(203000000, sub(x[i], split)));
                x[i] = add(x[i], mul(t, sub(x[i], add(split, split))));
            }
            a.split[ch] = split;
        }
    }

    // The driven stage: a curve, its darkening, its centre held. Left and right
    // differ a little in drive and in their curve's offset, so harmonics spread.
    void stage(const i32 (&table)[129], i32 amount, i32 most, i32 loss) {
        Gain drive[2], makeup;
        const i32 square = mul(amount, amount);
        const i32 q12 = 4096 + static_cast<i32>(((static_cast<u32>(square) >> 16) * static_cast<u32>(most)) >> 15);
        drive[0].set(q12);
        drive[1].set(q12 + (q12 >> 4));
        // Makeup: what brings a fairly quiet input back to where it was, as the
        // drive lifts that more than it lifts the peaks.
        const i32 reference = kQuarter >> 2;
        const i32 out = shaped(table, drive[0].apply(reference)) >> 12;
        i32 gain = out > 0 ? reference / out : 4096;
        gain = gain < 300 ? 300 : gain > 8192 ? 8192 : gain;
        makeup.set(gain);
        const i32 wet = amount >= kQuarter ? kUnit : amount << 2;  // clean until it fades in
        Audio& a = m.audio;
        i32* channel[2] = {l, r};
        for (u32 ch = 0; ch < 2; ++ch) {
            i32* x = channel[ch];
            const Gain g = drive[ch];
#if defined(__bfin__)
            StageRaw sr;
            sr.x = x;
            sr.table = table;
            sr.drive_q12 = g.q12;
            sr.drive_limit = g.limit;
            sr.makeup_q12 = makeup.q12;
            sr.makeup_limit = makeup.limit;
            sr.loss = loss;
            sr.wet = wet;
            sr.post = a.post[ch];
            sr.in = a.dc_in[ch];
            sr.held = a.dc_out[ch];
            sr.floor = kMinimum + 1;
            sr.top = kMaximum;
            sr.bottom = kMinimum;
            sr.pole = 2134900000;
            chroma_stage_raw(&sr);
            a.post[ch] = sr.post;
            a.dc_in[ch] = sr.in;
            a.dc_out[ch] = sr.held;
            continue;
#endif
            i32 post = a.post[ch], in = a.dc_in[ch], held = a.dc_out[ch];
            // The curve first, then the filters: two loops, each with the registers it needs.
            i32 y[kN];
            for (u32 i = 0; i < kN; ++i) y[i] = makeup.apply(shaped(table, g.apply(x[i])));
            for (u32 i = 0; i < kN; ++i) {
                post = add(post, mul(loss, sub(y[i], post)));
                const i32 centred = add(sub(post, in), mul(held, 2134900000));  // about 20 Hz
                in = post;
                held = centred;
                x[i] = blend(x[i], centred, wet);
            }
            a.post[ch] = post;
            a.dc_in[ch] = in;
            a.dc_out[ch] = held;
        }
    }

    // An all-pass a channel, opposite: left and right part by phase, not by level.
    void parted(i32 amount) {
        const i32 wet = mul(amount, 1610612736);  // up to 0.75
        Audio& a = m.audio;
        i32* channel[2] = {l, r};
        for (u32 ch = 0; ch < 2; ++ch) {
            i32* x = channel[ch];
            const i32 k = ch ? -1395864371 : 1395864371;  // +-0.65
            i32 x1 = a.ap[ch * 2], y1 = a.ap[ch * 2 + 1];
            for (u32 i = 0; i < kN; ++i) {
                const i32 in = x[i] >> 1;
                const i32 y = add(mul(k, sub(in, y1)), x1);
                x1 = in;
                y1 = y;
                x[i] = blend(x[i], add(y, y), wet);
            }
            a.ap[ch * 2] = x1;
            a.ap[ch * 2 + 1] = y1;
        }
    }

    void warm(i32 amount) {
        // Squeezed gently a block at a time, then a soft saturation, then spread.
        i32 peak = 0;
        for (u32 i = 0; i < kN; ++i) {
            const i32 a = l[i] < 0 ? ~l[i] : l[i], b = r[i] < 0 ? ~r[i] : r[i];
            if (a > peak) peak = a;
            if (b > peak) peak = b;
        }
        Audio& a = m.audio;
        a.level = peak > a.level ? add(a.level, (peak - a.level) >> 2) : a.level - (a.level >> 7);
        const i32 over = a.level > 107374182 ? mul(a.level - 107374182, amount) : 0;  // above -26 dB
        const i32 target = sub(kHalf + mul(amount, 322122547), add(over, over));  // Q30: +3 dB less what it squeezes
        const i32 gain = target < 214748365 ? 214748365 : target;
        const i32 step = (gain - m.ramp[0]) >> 6;
        i32 now = m.ramp[0];
        for (u32 i = 0; i < kN; ++i) {
            now += step;
            const i32 x = mul(l[i], now), y = mul(r[i], now);
            const i32 u = add(x, x), v = add(y, y);
            l[i] = add(u, mul(amount, sub(soft(u), u)) >> 1);
            r[i] = add(v, mul(amount, sub(soft(v), v)) >> 1);
        }
        m.ramp[0] = gain;
        parted(amount);
    }

    // A resonant filter that the fuzz drives: Tilt is where it sits, Amount how
    // hard it sings. Left and right sit a little apart and drift, so it beats.
    void howl(i32 amount) {
        Gain drive;
        drive.set(8192 + static_cast<i32>(((static_cast<u32>(mul(amount, amount)) >> 16) * 90000u) >> 15));
        const i32 q = 751619277 - mul(amount, 601295421);  // damping 0.35..0.07 of full scale
        const i32 place = curve(kCutoff, kQuarter + mul(control(c[kTilt]), 1288490189));
        const i32 beat = wander(5, 180) >> 5;
        const i32 wet = amount >= kQuarter ? kUnit : amount << 2;
        const i32 level = 1288490189 - mul(amount, 859000000);  // 0.6..0.2: it gets louder as it sings
        Audio& a = m.audio;
        i32* channel[2] = {l, r};
        for (u32 ch = 0; ch < 2; ++ch) {
            i32* x = channel[ch];
            // Short of full scale, so the left's can't overflow: a negative f would undo the damping, and it would scream.
            const i32 f = mul(place, ch ? 1900000000 + beat : 2080000000 - beat);
#if defined(__bfin__)
            HowlRaw hr;
            hr.x = x;
            hr.drive_q12 = drive.q12;
            hr.drive_limit = drive.limit;
            hr.f = f;
            hr.q = q;
            hr.level = level;
            hr.wet = wet;
            hr.band = a.band[ch];
            hr.low = a.low[ch];
            hr.floor = kMinimum + 1;
            hr.top = kMaximum;
            hr.bottom = kMinimum;
            chroma_howl_raw(&hr);
            a.band[ch] = hr.band;
            a.low[ch] = hr.low;
            continue;
#endif
            i32 band = a.band[ch], low = a.low[ch];
            for (u32 i = 0; i < kN; ++i) {
                const i32 in = gentle(drive.apply(x[i]));
                low = add(low, mul(f, band));
                const i32 damped = mul(q, band);
                const i32 high = sub(sub(in >> 1, low), add(damped, damped));
                band = gentle(add(band, mul(f, high)));
                x[i] = blend(x[i], mul(add(band, low), level), wet);
            }
            a.band[ch] = band;
            a.low[ch] = low;
        }
    }

    // Each note lifts a gate that opens slowly; one side blooms after the other.
    // A note counts only once the last has fallen away.
    void swell(i32 amount) {
        i32 peak = 0;
        for (u32 i = 0; i < kN; ++i) {
            const i32 a = l[i] < 0 ? ~l[i] : l[i], b = r[i] < 0 ? ~r[i] : r[i];
            if (a > peak) peak = a;
            if (b > peak) peak = b;
        }
        Audio& a = m.audio;
        // A note is the level jumping over what it has been for about 100 ms: a held
        // sound's waveform dips for less than that, and a quick run counts as one.
        if (m.swell_hold) --m.swell_hold;
        if (!m.swell_hold && peak > 8589934 && (peak >> 1) > a.level) {  // above -48 dB
            m.swell_open = 1;
            m.swell_hold = 24;
        } else if (a.level < 2147483) {  // below -60 dB
            m.swell_open = 0;
        }
        a.level = peak > a.level ? peak : a.level - (a.level >> 6);
        // A new note first ducks what's sounding, over about 4 ms, so it doesn't click.
        const bool ducking = m.swell_hold > 21;
        const i32 rise = curve(kSwellRise, amount);
        i32* channel[2] = {l, r};
        for (u32 ch = 0; ch < 2; ++ch) {
            i32 g = m.swell_gain[ch];
            const i32 start = g;
            if (ducking) g >>= 2;
            else g = m.swell_open ? add(g, mul(ch ? rise - (rise >> 2) : rise, kUnit - g)) : g - (g >> 5);
            const i32 step = (g >> 6) - (start >> 6);
            i32 now = start;
            i32* x = channel[ch];
            for (u32 i = 0; i < kN; ++i) {
                now += step;
                x[i] = mul(x[i], now);
            }
            m.swell_gain[ch] = g;
        }
    }

    void character(u32 effect) {
        const i32 amount = control(c[kCharacterAmount]);
        tilted();
        if (effect == kDrive) {
            stage(kTubeCurve, amount, 90000, 1500000000 - mul(amount, 600000000));
            parted(amount >> 1);
        }
        else if (effect == kWarm) warm(amount);
        else if (effect == kFuzz) {
            stage(kFuzzCurve, amount, 240000, 950000000 + mul(control(c[kTilt]), 900000000));
            parted(amount >> 1);
        }
        else if (effect == kHowl) {
            howl(amount);
            parted(amount);
        }
        else swell(amount);
    }

    // --- Movement: everything below starts from a mono source and spreads it. ---

    // Two voices a little late, each on the other's side, at different lengths,
    // their lengths drifting: an overdub, and with Drift, an unsteady one.
    void twin(i32 amount) {
        const i32 drift = control(c[kDrift]);
        const i32 base = curve(kTwinDelay, c[kRate]);
        const i32 slow0 = wander(0, 90), slow1 = wander(1, 130);
        const i32 depth = 24 + (drift >> 21);  // Q8 frames of the delay a wander may move, per 256
        const i32 target[2] = {base + (slow0 >> 22) * depth / 8, base + (base >> 2) + (base >> 4) + (slow1 >> 22) * depth / 8};
        const i32 step[2] = {(target[0] - m.ramp[1]) >> 6, (target[1] - m.ramp[2]) >> 6};
        const i32 mix = mul(amount, 1610612736);  // up to 0.75
        // Each block's frames run out of line, so their loop has the registers to itself.
        ready_ramps(kMoveLine, m.ramp + 1, step, 2, false);
        twin_frames(mix, step);
        m.ramp[1] = target[0];
        m.ramp[2] = target[1];
    }
    __attribute__((noinline)) void twin_frames(i32 mix, const i32* step) {
        const Reader line{this->line[kMoveLine], kMoveFrames - 1};
        const u32 mask = kMoveFrames - 1;
        const i32 step0 = step[0], step1 = step[1];
        u32 w = m.write[kMoveLine];
        i32 d0 = m.ramp[1], d1 = m.ramp[2];
        for (u32 i = 0; i < kN; ++i, ++w) {
            this->line[kMoveLine][w & mask] = pack(l[i], r[i]);
            d0 += step0;
            d1 += step1;
            const i32 a = line.tap_right(w, static_cast<u32>(d0), w + 1), b = line.tap_left(w, static_cast<u32>(d1), w + 1);
            l[i] = add(l[i], mul(mix, a));
            r[i] = add(r[i], mul(mix, b));
        }
        m.write[kMoveLine] = w;
    }

    // Only the delayed voice, its delay swayed: pitch that moves. Left and right
    // sway apart from the start; Drift takes them further and off the sine.
    void vibe(i32 amount) {
        const i32 drift = control(c[kDrift]);
        const u32 step_phase = curve(kRateStep, c[kRate]);
        const u32 phase = lfo(0, step_phase);
        const i32 spread = 214748365 + mul(drift, 751619276);  // of a half cycle: 0.1..0.45
        const i32 a0 = wave(phase), a1 = wave(phase + (static_cast<u32>(spread) << 1));
        const i32 w0 = wander(0, 40), w1 = wander(1, 40);
        const i32 s0 = add(mul(a0, kUnit - drift), mul(w0, drift)), s1 = add(mul(a1, kUnit - drift), mul(w1, drift));
        // Depth: up to 5.5 ms, narrower as the rate rises, so it stays a vibrato.
        const i32 rate_scale = kUnit - mul(control(c[kRate]), 1503238553);
        const i32 depth = mul(mul(amount, rate_scale), 62000) + 60;
        const i32 centre = 66000;  // Q8: about 5.8 ms
        const i32 target[2] = {centre + mul(s0, depth), centre + mul(s1, depth)};
        const i32 step[2] = {(target[0] - m.ramp[1]) >> 6, (target[1] - m.ramp[2]) >> 6};
        ready_ramps(kMoveLine, m.ramp + 1, step, 2, false);
        vibe_frames(step);
        m.ramp[1] = target[0];
        m.ramp[2] = target[1];
    }
    __attribute__((noinline)) void vibe_frames(const i32* step) {
        const Reader line{this->line[kMoveLine], kMoveFrames - 1};
        const u32 mask = kMoveFrames - 1;
        const i32 step0 = step[0], step1 = step[1];
        u32 w = m.write[kMoveLine];
        i32 d0 = m.ramp[1], d1 = m.ramp[2];
        for (u32 i = 0; i < kN; ++i, ++w) {
            this->line[kMoveLine][w & mask] = pack(l[i], r[i]);
            d0 += step0;
            d1 += step1;
            l[i] = line.tap_left(w, static_cast<u32>(d0), w + 1);
            r[i] = line.tap_right(w, static_cast<u32>(d1), w + 1);
        }
        m.write[kMoveLine] = w;
    }

    // First-order all-passes, one multiply each, two to six of them as Amount
    // rises, on one chain from both sides. Left hears the whole chain and right
    // an earlier point on it, so their notches fall in different places and the
    // two trade across the sweep. Above 75% only the feedback and depth still grow.
    void swirl(i32 amount) {
        const i32 drift = control(c[kDrift]);
        const u32 phase = lfo(0, curve(kRateStep, c[kRate]));
        const bool all = amount >= 1610612736;
        const u32 count = all ? 3 : 1 + (static_cast<u32>(amount) >> 29);  // 1..3 pairs
        const i32 part = all ? kUnit : static_cast<i32>((static_cast<u32>(amount) << 3) >> 1);  // through this pair, Q31
        const i32 back = 214748365 + mul(amount, 859000000);  // feedback 0.1..0.5
        const i32 depth = 858993459 + mul(amount, 1073741824);
        const i32 jitter = mul(wander(0, 40), drift);
        const i32 sweep = wave(phase) >> 1;
        const i32 place = add(add(858993459, mul(add(sweep, jitter), depth)), kHalf >> 2);
        const i32 target = curve(kSweep, place);
        const i32 step = (target >> 6) - (m.ramp[1] >> 6);
        i32 k = m.ramp[1];
        Audio& a = m.audio;
#if defined(__bfin__)
        SwirlRaw sr;
        sr.l = l;
        sr.r = r;
        sr.state = a.swirl[0][0];
        sr.k = k;
        sr.step = step;
        sr.back = back;
        sr.part = part;
        sr.fed = a.swirl_back[0];
        sr.count = count;
        sr.floor = kMinimum + 1;
        chroma_swirl_raw(&sr);
        a.swirl_back[0] = sr.fed;
        m.ramp[1] = target;
        return;
#endif
        i32 fed = a.swirl_back[0];
        for (u32 i = 0; i < kN; ++i) {
            k += step;
            i32 v = add(add(l[i] >> 1, r[i] >> 1), mul(back, fed)) >> 1;
            i32 earlier = v, before = v;
            i32* state = a.swirl[0][0];
            for (u32 pair = 0; pair < count; ++pair) {
                earlier = before;
                before = v;
                for (u32 st = 0; st < 2; ++st, state += 2) {
                    const i32 y = add(mul(k, sub(v, state[1])), state[0]);
                    state[0] = v;
                    state[1] = y;
                    v = y;
                }
            }
            // The last pair comes in with Amount, so the count never steps.
            const i32 wet0 = blend(before, v, part), wet1 = blend(earlier, before, part);
            fed = add(wet0, wet0);
            const i32 out0 = add(l[i] >> 1, wet0), out1 = add(r[i] >> 1, wet1);
            l[i] = add(out0, out0 >> 2);
            r[i] = add(out1, out1 >> 2);
        }
        a.swirl_back[0] = fed;
        m.ramp[1] = target;
    }

    // Each side's level on its own swing, well apart, softer or square
    // with Amount; Drift loosens its rate and its depth.
    void trem(i32 amount) {
        const i32 drift = control(c[kDrift]);
        const i32 loose = mul(wander(0, 24), drift);
        const u32 base = curve(kRateStep, c[kRate]);
        const u32 phase = lfo(0, static_cast<u32>(static_cast<i32>(base) + (loose >> 14) * static_cast<i32>(base >> 15)));
        const i32 sharp = 4096 + (amount >> 18);  // Q12: 1..2 and up as it squares
        Gain edge;
        edge.set(sharp + ((amount >> 16) * (amount >> 16) >> 16) * 4);
        const i32 loosen = wander(1, 12);
        const i32 depth = mul(amount, sub(kUnit, mul(loosen < 0 ? -loosen : loosen, drift)));
        for (u32 ch = 0; ch < 2; ++ch) {
            const i32 swing = limit(edge.apply(wave(phase + (ch ? 0x60000000u : 0))));
            // 1 - depth at the bottom of its swing, 1 at the top.
            const i32 raised = add(swing, kHalf + kQuarter);
            const i32 target = sub(kUnit, mul(depth, sub(kUnit, add(raised >> 1, kQuarter))));
            const i32 step = (target >> 6) - (m.ramp[1 + ch] >> 6);
            i32 g = m.ramp[1 + ch];
            i32* x = ch ? r : l;
            for (u32 i = 0; i < kN; ++i) {
                g += step;
                x[i] = mul(x[i], g);
            }
            m.ramp[1 + ch] = target;
        }
    }

    // Two overlapping grains a channel, read at the new speed. The right's grains
    // fall between the left's and it runs a little sharp, so an interval opens
    // out as it's played. Drift coarsens it and unsettles it.
    void pitch(i32 amount) {
        const i32 drift = control(c[kDrift]);
        const i32 ratio = curve(kPitchRatio, c[kRate]);
        const i32 unsettled = mul(wander(0, 30), drift) >> 8;
        // Grain 2048 frames: the phase's step is (1 - ratio) / 2048 of 2^32, Q16 ratio.
        const i32 off = 65536 - ratio;
        const i32 inc0 = off * 32 + (unsettled >> 2);
        const i32 inc1 = off * 32 - (off * 32 >> 8) - (unsettled >> 2);
        const u32 coarse = static_cast<u32>(drift) >> 28;  // 0..7 bits fewer than 16
        const u32 keep = ~((1u << (coarse + 16)) - 1);
        const i32 round = static_cast<i32>(1u << (coarse + 15));
        // Each grain reads (its phase >> 13) + 16384 (Q8) frames back: 64 frames and up to 2,047 more.
        ready_grain(m.pitch_phase[0], static_cast<u32>(inc0));
        ready_grain(m.pitch_phase[0] + 0x80000000u, static_cast<u32>(inc0));
        ready_grain(m.pitch_phase[1] + 0x40000000u, static_cast<u32>(inc1));
        ready_grain(m.pitch_phase[1] + 0xc0000000u, static_cast<u32>(inc1));
        {
#if defined(__bfin__)
            PitchRaw a;
            a.words = line[kMoveLine];
            a.l = l;
            a.r = r;
            a.w = m.write[kMoveLine];
            a.phase[0] = m.pitch_phase[0];
            a.phase[1] = m.pitch_phase[1];
            a.inc[0] = static_cast<u32>(inc0);
            a.inc[1] = static_cast<u32>(inc1);
            a.keep = keep;
            a.round = round;
            a.mix = amount;
            a.mask = kMoveFrames - 1;
            chroma_pitch_raw(&a);
            m.pitch_phase[0] = a.phase[0];
            m.pitch_phase[1] = a.phase[1];
            m.write[kMoveLine] = a.w;
#else
            pitch_frames(amount, inc0, inc1, keep, round);
#endif
        }
    }
    // Readies what a grain reads this block: its phase runs from `phase` by `inc` a frame (it may fall: inc as signed).
    void ready_grain(u32 phase, u32 inc) {
        const bool up = static_cast<i32>(inc) >= 0;
        const u32 low = phase + (up ? inc : inc * 64), high = phase + (up ? inc * 64 : inc);
        if (low <= high) {
            ready_taps(kMoveLine, static_cast<i32>(low >> 21) + 64, static_cast<i32>(high >> 21) + 64, false);
        } else {  // past the top, from 0 again
            ready_taps(kMoveLine, static_cast<i32>(low >> 21) + 64, 2047 + 64, false);
            ready_taps(kMoveLine, 64, static_cast<i32>(high >> 21) + 64, false);
        }
    }
    __attribute__((noinline)) void pitch_frames(i32 mix, i32 inc0, i32 inc1, u32 keep, i32 round) {
        const Reader line{this->line[kMoveLine], kMoveFrames - 1};
        const u32 mask = kMoveFrames - 1;
        u32 w = m.write[kMoveLine];
        u32 p0 = m.pitch_phase[0], p1 = m.pitch_phase[1];
        for (u32 i = 0; i < kN; ++i, ++w) {
            this->line[kMoveLine][w & mask] = pack(l[i], r[i]);
            p0 += static_cast<u32>(inc0);
            p1 += static_cast<u32>(inc1);
            const u32 a = p0, b = p0 + 0x80000000u, e = p1 + 0x40000000u, f = p1 + 0xc0000000u;
            const i32 x = mul(line.tap_left(w, (a >> 13) + 16384, w + 1), window(a)) + mul(line.tap_left(w, (b >> 13) + 16384, w + 1), window(b));
            const i32 y = mul(line.tap_right(w, (e >> 13) + 16384, w + 1), window(e)) + mul(line.tap_right(w, (f >> 13) + 16384, w + 1), window(f));
            const i32 cx = static_cast<i32>(static_cast<u32>(add(x, round)) & keep), cy = static_cast<i32>(static_cast<u32>(add(y, round)) & keep);
            l[i] = blend(l[i], cx, mix);
            r[i] = blend(r[i], cy, mix);
        }
        m.pitch_phase[0] = p0;
        m.pitch_phase[1] = p1;
        m.write[kMoveLine] = w;
    }

    void movement(u32 effect) {
        const i32 amount = control(c[kMovementAmount]);
        if (effect == kTwin) twin(amount);
        else if (effect == kVibe) vibe(amount);
        else if (effect == kSwirl) swirl(amount);
        else if (effect == kTrem) trem(amount);
        else pitch(amount);
    }

    // --- Diffusion. ---

    // Dusk and tape share a chassis: two lengths, each side's repeats feeding the
    // other side, so a note walks across and spreads.
    void echo(i32 amount, u32 target_left, u32 target_right, i32 dark, i32 low_cut, i32 sway, i32 grit, i32 wow) {
        // Feedback rises to 0.8 by 85% of the control, then past 1 into the loop's limit.
        const i32 knee = 1825361100;
        const i32 fb = amount < knee ? mul(amount, 2021161080) : add(1717986918, mul(amount - knee, 1800000000) << 2);
        const i32 wet = amount < kQuarter ? amount << 1 : kHalf + mul(amount - kQuarter, 572662306);
        Gain feedback;
        feedback.set(fb >> 19);
        const u32 slow = lfo(1, 1800000u), quick = lfo(2, 14000000u);
        const i32 mod0 = add(mul(wave(slow), sway), mul(wave(quick), wow)), mod1 = add(mul(wave(slow + 0x60000000u), sway), mul(wave(quick + 0x2a000000u), wow));
        const i32 d0_end = static_cast<i32>(target_left) + (mod0 >> 16), d1_end = static_cast<i32>(target_right) + (mod1 >> 16);
        // The delays glide to their marks, about 90 ms, which bends the repeats as Time turns.
        const i32 end0 = m.ramp[3] + ((d0_end - m.ramp[3]) >> 6), end1 = m.ramp[4] + ((d1_end - m.ramp[4]) >> 6);
        const i32 step[2] = {(end0 - m.ramp[3]) >> 6, (end1 - m.ramp[4]) >> 6};
        // It reads before it writes.
        ready_ramps(kDiffuseLine, m.ramp + 3, step, 2, true);
        {
#if defined(__bfin__)
            EchoRaw a;
            a.words = line[kDiffuseLine];
            a.l = l;
            a.r = r;
            a.w = m.write[kDiffuseLine];
            a.d[0] = m.ramp[3];
            a.d[1] = m.ramp[4];
            a.step[0] = step[0];
            a.step[1] = step[1];
            a.low[0] = m.audio.echo_low[0];
            a.low[1] = m.audio.echo_low[1];
            a.high[0] = m.audio.echo_high[0];
            a.high[1] = m.audio.echo_high[1];
            a.dark = dark;
            a.low_cut = low_cut;
            a.feedback = feedback.q12 << 19;  // under_one
            a.limit = 1431655765;
            a.floor = kMinimum + 1;
            a.mask = kDiffuseFrames - 1;
            a.grit = grit;
            a.wet = wet;
            chroma_echo_raw(&a);
            m.audio.echo_low[0] = a.low[0];
            m.audio.echo_low[1] = a.low[1];
            m.audio.echo_high[0] = a.high[0];
            m.audio.echo_high[1] = a.high[1];
            m.write[kDiffuseLine] = a.w;
#else
            echo_frames(wet, step, dark, low_cut, grit, feedback);
#endif
        }
        m.ramp[3] = end0;
        m.ramp[4] = end1;
    }
    __attribute__((noinline)) void echo_frames(i32 wet, const i32* step, i32 dark, i32 low_cut, i32 grit, const Gain& feedback) {
        const Reader line{this->line[kDiffuseLine], kDiffuseFrames - 1};
        const u32 mask = kDiffuseFrames - 1;
        Audio& a = m.audio;
        const i32 step0 = step[0], step1 = step[1];
        u32 w = m.write[kDiffuseLine];
        i32 d0 = m.ramp[3], d1 = m.ramp[4];
        i32 low0 = a.echo_low[0], low1 = a.echo_low[1], high0 = a.echo_high[0], high1 = a.echo_high[1];
        for (u32 i = 0; i < kN; ++i, ++w) {
            d0 += step0;
            d1 += step1;
            const i32 y0 = line.tap_left(w, static_cast<u32>(d0), w), y1 = line.tap_right(w, static_cast<u32>(d1), w);
            low0 = add(low0, mul(dark, sub(y0, low0)));
            low1 = add(low1, mul(dark, sub(y1, low1)));
            high0 = add(high0, mul(low_cut, sub(low0, high0)));
            high1 = add(high1, mul(low_cut, sub(low1, high1)));
            const i32 out0 = sub(low0, high0), out1 = sub(low1, high1);
            // Each side's loop runs through the other, and through its limit.
            const i32 in0 = add(l[i], feedback.under_one(out1)), in1 = add(r[i], feedback.under_one(out0));
            this->line[kDiffuseLine][w & mask] = pack(static_cast<i32>(static_cast<u32>(limit(in0)) & static_cast<u32>(grit)), static_cast<i32>(static_cast<u32>(limit(in1)) & static_cast<u32>(grit)));
            l[i] = add(l[i], mul(wet, sub(out0, l[i] >> 2)));
            r[i] = add(r[i], mul(wet, sub(out1, r[i] >> 2)));
        }
        a.echo_low[0] = low0;
        a.echo_low[1] = low1;
        a.echo_high[0] = high0;
        a.echo_high[1] = high1;
        m.write[kDiffuseLine] = w;
    }

    // The tank, at half rate on one ring of 32-bit words: left feeds one side of
    // a figure of eight and right the other, through two all-passes each; each
    // loop has a swayed all-pass, a line, a low-pass, another all-pass and another
    // line, then crosses over. Time runs it from a chamber to a cloud.
    void cloud(i32 amount) {
        const i32 time = control(c[kTime]), drift = control(c[kDrift]);
        // The lengths at the half rate, scaled by size; each line's place in the
        // ring is fixed at its largest size, so size only moves its read point.
        static const u32 kBase[8] = {105, 79, 281, 205, 498, 3300, 1334, 2757};
        static const u32 kOther[4] = {673, 3125, 1968, 2344};
        const i32 size_target = curve(kCloudSize, time);
        m.cloud_size += (size_target - m.cloud_size) >> 5;
        Tank t;
        for (u32 k = 0; k < 8; ++k) t.length[k] = (kBase[k] * static_cast<u32>(m.cloud_size)) >> 16;
        for (u32 k = 0; k < 4; ++k) t.length[8 + k] = (kOther[k] * static_cast<u32>(m.cloud_size)) >> 16;
        t.decay = curve(kCloudDecay, time);
        t.damp = curve(kCloudDamp, time);
        t.wet_level = curve(kCloudWet, time);
        // Sway: a few steps' worth, more with Drift. Q8 steps.
        const u32 slow = lfo(1, 3500000u);
        const i32 sway_depth = 400 + (drift >> 18);
        t.sway0 = (wave(slow) >> 16) * sway_depth >> 15;
        t.sway1 = (wave(slow + 0x50000000u) >> 16) * sway_depth >> 15;
        // Every word the block's reads reach, at the level now: each line's end, the swayed reads, the taps.
        const Book& book = m.book[kDiffuseLine];
        if (book.falls || book.written < kCloudSteps) {
            const u32* L = t.length;
            const u32 whole0 = ((L[4] << 8) + static_cast<u32>(t.sway0 + 9000)) >> 8, whole1 = ((L[8] << 8) + static_cast<u32>(t.sway1 + 9000)) >> 8;
            static const opxy::u8 kLine[20] = {0, 1, 2, 3, 4, 4, 5, 5, 5, 6, 7, 7, 8, 8, 9, 9, 9, 10, 11, 11};
            const u32 off[20] = {L[0], L[1], L[2], L[3], whole0, whole0 + 1, L[5], L[5] >> 1, L[5] >> 2, L[6], L[7], L[7] >> 1,
                                 whole1, whole1 + 1, L[9], L[9] >> 1, L[9] >> 2, L[10], L[11], L[11] >> 1};
            const u32 count = 0u - m.cloud_at, fine = clean(kDiffuseLine, kCloudSteps);
            if (fine < kCloudSteps)
                for (u32 k = 0; k < 20; ++k) ready_cloud(kLine[k], off[k], count, fine);
        }
        {
#if defined(__bfin__)
            cloud_raw(amount, t);
#else
            cloud_steps(amount, t);
#endif
        }
    }
#if defined(__bfin__)
    void cloud_raw(i32 amount, const Tank& t) {
        const u32* const kFirst = kCloudFirst;
        const u32* L = t.length;
        const u32 read0 = (L[4] << 8) + static_cast<u32>(t.sway0 + 9000), read1 = (L[8] << 8) + static_cast<u32>(t.sway1 + 9000);
        const u32 whole0 = read0 >> 8, whole1 = read1 >> 8;
        CloudRaw a;
        const u32 off[32] = {kFirst[0], kFirst[0] + L[0], kFirst[2], kFirst[2] + L[2], kFirst[1], kFirst[1] + L[1], kFirst[3], kFirst[3] + L[3],
                             kFirst[4] + whole0, kFirst[4] + whole0 + 1, kFirst[4], kFirst[5], kFirst[5] + L[5], kFirst[6], kFirst[6] + L[6],
                             kFirst[7], kFirst[7] + L[7], kFirst[8] + whole1, kFirst[8] + whole1 + 1, kFirst[8], kFirst[9], kFirst[9] + L[9],
                             kFirst[10], kFirst[10] + L[10], kFirst[11], kFirst[11] + L[11],
                             kFirst[5] + (L[5] >> 1), kFirst[9] + (L[9] >> 2), kFirst[11] + (L[11] >> 1),
                             kFirst[9] + (L[9] >> 1), kFirst[5] + (L[5] >> 2), kFirst[7] + (L[7] >> 1)};
        for (u32 k = 0; k < 32; ++k) a.off[k] = off[k];
        a.words = line[kDiffuseLine];
        a.l = l;
        a.r = r;
        a.at = m.cloud_at;
        a.gain_in = 751619277;
        a.damp = t.damp;
        a.decay = t.decay;
        a.k[0] = 1610612736;
        a.k[1] = 1342177280;
        a.k[2] = 1503238553;
        a.k[3] = 1073741824;
        a.wet = t.wet_level;
        a.mix = amount;
        a.read[0] = static_cast<i32>(256 - (read0 & 255));
        a.read[1] = static_cast<i32>(read0 & 255);
        a.read[2] = static_cast<i32>(256 - (read1 & 255));
        a.read[3] = static_cast<i32>(read1 & 255);
        a.floor = kMinimum + 1;
        a.mask = 32767;
        Audio& au = m.audio;
        for (u32 k = 0; k < 2; ++k) {
            a.pass[k] = au.cloud_pass[k];
            a.in[k] = au.cloud_in[k];
            a.back[k] = au.cloud_back[k];
            a.low[k] = au.cloud_damp[k];
            a.last[k] = au.cloud_last[k];
            a.now[k] = au.cloud_now[k];
        }
        chroma_cloud_raw(&a);
        for (u32 k = 0; k < 2; ++k) {
            au.cloud_pass[k] = a.pass[k];
            au.cloud_in[k] = a.in[k];
            au.cloud_back[k] = a.back[k];
            au.cloud_damp[k] = a.low[k];
            au.cloud_last[k] = a.last[k];
            au.cloud_now[k] = a.now[k];
        }
        m.cloud_at = a.at;
    }
#endif
    __attribute__((noinline)) void cloud_steps(i32 amount, const Tank& t) {
        const Ring ring{line[kDiffuseLine]};
        i32* words = line[kDiffuseLine];
        const u32 mask = 32767;
        const u32* const kFirst = kCloudFirst;
        u32 length[12];
        for (u32 k = 0; k < 12; ++k) length[k] = t.length[k];
        const i32 decay = t.decay, damp = t.damp, wet_level = t.wet_level, sway0 = t.sway0, sway1 = t.sway1;
        const i32 gain_in = 751619277;  // 0.35
        Audio& a = m.audio;
        i32 pass0 = a.cloud_pass[0], pass1 = a.cloud_pass[1];
        i32 back0 = a.cloud_back[0], back1 = a.cloud_back[1];
        i32 damp0 = a.cloud_damp[0], damp1 = a.cloud_damp[1];
        i32 last0 = a.cloud_last[0], last1 = a.cloud_last[1], now0 = a.cloud_now[0], now1 = a.cloud_now[1];
        u32 at = m.cloud_at;
        const i32 k1 = 1610612736, k2 = 1342177280;  // 0.75, 0.625: the input all-passes
        const i32 k3 = 1503238553;                   // 0.7: the loops' first all-pass
        const i32 k4 = 1073741824;                   // 0.5: their second
        const i32 mix = amount;
        // Two frames at a time, so the loop doesn't branch: the first halfway between
        // the last two steps' outputs, the second a step of the tank.
        for (u32 i = 0; i < kN; i += 2) {
            pass0 = add(pass0, l[i] >> 1);
            pass1 = add(pass1, r[i] >> 1);
            l[i] = blend(l[i], add(last0 >> 1, now0 >> 1), mix);
            r[i] = blend(r[i], add(last1 >> 1, now1 >> 1), mix);
            pass0 = add(pass0, l[i + 1] >> 1);
            pass1 = add(pass1, r[i + 1] >> 1);
            {
                --at;
                const u32 count = 0u - at;  // the steps run, this one included
                // Input all-passes, each side's own.
                a.cloud_in[0] = add(a.cloud_in[0], mul(damp, sub(mul(pass0, gain_in), a.cloud_in[0])));
                a.cloud_in[1] = add(a.cloud_in[1], mul(damp, sub(mul(pass1, gain_in), a.cloud_in[1])));
                i32 x0 = a.cloud_in[0], x1 = a.cloud_in[1];
                pass0 = pass1 = 0;
                x0 = ring_pass(ring, at + kFirst[0], length[0], k1, x0, count);
                x0 = ring_pass(ring, at + kFirst[2], length[2], k2, x0, count);
                x1 = ring_pass(ring, at + kFirst[1], length[1], k1, x1, count);
                x1 = ring_pass(ring, at + kFirst[3], length[3], k2, x1, count);
                // Loop one.
                i32 v = add(x0, mul(decay, back1));
                {
                    const u32 read = (length[4] << 8) + static_cast<u32>(sway0 + 9000);
                    const u32 whole = read >> 8, part = read & 255;
                    const i32 d = (ring.get(at + kFirst[4] + whole, whole, count) >> 8) * static_cast<i32>(256 - part) +
                                  (ring.get(at + kFirst[4] + whole + 1, whole + 1, count) >> 8) * static_cast<i32>(part);
                    const i32 fed = add(v, mul(k3, d));
                    words[(at + kFirst[4]) & mask] = fed;
                    v = sub(d, mul(k3, fed));
                }
                words[(at + kFirst[5]) & mask] = v;
                v = ring.get(at + kFirst[5] + length[5], length[5], count);
                damp0 = add(damp0, mul(damp, sub(v, damp0)));
                v = mul(damp0, decay);
                v = ring_pass(ring, at + kFirst[6], length[6], k4, v, count);
                words[(at + kFirst[7]) & mask] = v;
                back0 = ring.get(at + kFirst[7] + length[7], length[7], count);
                // Loop two.
                v = add(x1, mul(decay, back0));
                {
                    const u32 read = (length[8] << 8) + static_cast<u32>(sway1 + 9000);
                    const u32 whole = read >> 8, part = read & 255;
                    const i32 d = (ring.get(at + kFirst[8] + whole, whole, count) >> 8) * static_cast<i32>(256 - part) +
                                  (ring.get(at + kFirst[8] + whole + 1, whole + 1, count) >> 8) * static_cast<i32>(part);
                    const i32 fed = add(v, mul(k3, d));
                    words[(at + kFirst[8]) & mask] = fed;
                    v = sub(d, mul(k3, fed));
                }
                words[(at + kFirst[9]) & mask] = v;
                v = ring.get(at + kFirst[9] + length[9], length[9], count);
                damp1 = add(damp1, mul(damp, sub(v, damp1)));
                v = mul(damp1, decay);
                v = ring_pass(ring, at + kFirst[10], length[10], k4, v, count);
                words[(at + kFirst[11]) & mask] = v;
                back1 = ring.get(at + kFirst[11] + length[11], length[11], count);
                // Each ear hears both loops, at different lengths: left and right never agree.
                const i32 t0 = add(ring.get(at + kFirst[5] + (length[5] >> 1), length[5] >> 1, count),
                                   sub(ring.get(at + kFirst[9] + (length[9] >> 2), length[9] >> 2, count), ring.get(at + kFirst[11] + (length[11] >> 1), length[11] >> 1, count)));
                const i32 t1 = add(ring.get(at + kFirst[9] + (length[9] >> 1), length[9] >> 1, count),
                                   sub(ring.get(at + kFirst[5] + (length[5] >> 2), length[5] >> 2, count), ring.get(at + kFirst[7] + (length[7] >> 1), length[7] >> 1, count)));
                last0 = now0;
                last1 = now1;
                now0 = mul(t0, wet_level);
                now1 = mul(t1, wet_level);
                now0 = add(now0, now0 >> 1);
                now1 = add(now1, now1 >> 1);
            }
            l[i + 1] = blend(l[i + 1], now0, mix);
            r[i + 1] = blend(r[i + 1], now1, mix);
        }
        a.cloud_pass[0] = pass0;
        a.cloud_pass[1] = pass1;
        a.cloud_back[0] = back0;
        a.cloud_back[1] = back1;
        a.cloud_damp[0] = damp0;
        a.cloud_damp[1] = damp1;
        a.cloud_last[0] = last0;
        a.cloud_last[1] = last1;
        a.cloud_now[0] = now0;
        a.cloud_now[1] = now1;
        m.cloud_at = at;
    }

    // Two heads take slices of the recent past, each panned its own way. Turning
    // Time bends them as they play; Drift has them run double or half speed.
    // What they play goes back on the line, so the slices fold into themselves.
    void slice(i32 amount) {
        const i32 time = control(c[kTime]), drift = control(c[kDrift]);
        const u32 frames = static_cast<u32>(curve(kSliceFrames, time));
        const u32 inc = 0xffffffffu / frames;
        // The bend: how fast Time turned, dying away.
        const i32 moved = (time - m.last_time) >> 12;
        m.last_time = time;
        m.bend += moved * 8 - (m.bend >> 4);
        const i32 fb = amount >= 1932735283 ? add(1610612736, (amount - 1932735283) << 2) : mul(amount, 1789569706);  // to 0.75 by 90%, then on past 1
        Gain feedback;
        feedback.set(fb >> 19);
        const i32 wet = amount < kQuarter ? amount << 1 : kHalf + mul(amount - kQuarter, 572662306);
        ready_slice(frames, inc);
        {
#if defined(__bfin__)
            SliceRaw a;
            a.words = line[kDiffuseLine];
            a.heads = m.heads;
            a.write = &m.write[kDiffuseLine];
            a.inc = inc;
            a.bend = m.bend >> 8;
            a.top = static_cast<i32>((kDiffuseFrames - 4) << 8);
            a.feedback = feedback.q12 << 19;  // under_one
            a.limit = 1431655765;
            a.floor = kMinimum + 1;
            a.mask = kDiffuseFrames - 1;
            a.wet = wet;
            for (u32 i = 0; i < kN;) {
                a.l = l + i;
                a.r = r + i;
                a.count = kN - i;
                i += chroma_slice_raw(&a);
                if (i < kN) {  // a head starts a new slice in this frame
                    slice_frames(wet, frames, inc, drift, feedback, i, i + 1);
                    ++i;
                }
            }
#else
            slice_frames(wet, frames, inc, drift, feedback);
#endif
        }
    }
    // Readies what the two heads read this block: each moves at most 256 + |bend| (Q8) a frame, from where it is, or,
    // past the end of its slice, from where a new one starts it (one slice back or two), within the line's ends.
    void ready_slice(u32 frames, u32 inc) {
        const i32 bend = m.bend >> 8, top = static_cast<i32>((kDiffuseFrames - 4) << 8);
        const i32 reach = static_cast<i32>(kN) * (256 + (bend < 0 ? -bend : bend));
        for (u32 h = 0; h < 2; ++h) {
            const Head& head = m.heads[h];
            const i32 step = head.delta + bend;
            ready_span(kDiffuseLine, clamp(head.delay + step, 16384, top), clamp(head.delay + step * static_cast<i32>(kN), 16384, top), true);
            if (wraps(head.phase, inc))
                for (u32 times = 1; times <= 2; ++times) {
                    const i32 d = clamp(static_cast<i32>(frames * times + 64) << 8, 16384, top);  // where it starts
                    ready_span(kDiffuseLine, clamp(d - reach, 16384, top), clamp(d + reach, 16384, top), true);
                }
        }
    }
    static i32 clamp(i32 x, i32 low, i32 high) { return x < low ? low : x > high ? high : x; }
    // A new slice for a head: from about one slice back; Drift may double or halve it, and pans it anew.
    void new_slice(Head& head, u32 h, u32 frames, i32 drift) {
        const u32 pick = random();
        u32 speed = 256;
        if ((pick & 0xffff) < static_cast<u32>(drift) >> 16) speed = pick & 0x10000 ? 512 : 128;
        const i32 d = static_cast<i32>(frames * (1 + (speed >> 9))) + 64;
        head.delay = d << 8;
        head.delta = 256 - static_cast<i32>(speed);
        // Its pan: each head keeps to its own side, by a random margin.
        const i32 side = static_cast<i32>((pick >> 3) & 0x0fffffff);  // 0..0.125
        head.left = h ? side : kHalf + kQuarter - side;
        head.right = h ? kHalf + kQuarter - side : side;
    }
    // Each block's frames run with the two heads in locals; a head reads both sides of its frames at once.
    __attribute__((noinline)) void slice_frames(i32 wet, u32 frames, u32 inc, i32 drift, const Gain& feedback, u32 first = 0, u32 last = kN) {
        const Reader line{this->line[kDiffuseLine], kDiffuseFrames - 1};
        i32* const words = this->line[kDiffuseLine];
        const u32 mask = kDiffuseFrames - 1;
        const i32 bend = m.bend >> 8, top = static_cast<i32>((kDiffuseFrames - 4) << 8);
        Head h0 = m.heads[0], h1 = m.heads[1];
        u32 w = m.write[kDiffuseLine];
        for (u32 i = first; i < last; ++i, ++w) {
            u32 before = h0.phase;
            h0.phase += inc;
            if (__builtin_expect(h0.phase < before, 0)) new_slice(h0, 0, frames, drift);
            h0.delay += h0.delta + bend;
            if (h0.delay < 16384) h0.delay = 16384;
            if (h0.delay > top) h0.delay = top;
            before = h1.phase;
            h1.phase += inc;
            if (__builtin_expect(h1.phase < before, 0)) new_slice(h1, 1, frames, drift);
            h1.delay += h1.delta + bend;
            if (h1.delay < 16384) h1.delay = 16384;
            if (h1.delay > top) h1.delay = top;
            i32 a, b;
            line.tap_both(w, static_cast<u32>(h0.delay), w, a, b);
            const i32 v0 = mul(add(a >> 1, b >> 1), window(h0.phase));
            line.tap_both(w, static_cast<u32>(h1.delay), w, a, b);
            const i32 v1 = mul(add(a >> 1, b >> 1), window(h1.phase));
            i32 out0 = add(mul(v0, h0.left), mul(v1, h1.left));
            i32 out1 = add(mul(v0, h0.right), mul(v1, h1.right));
            out0 = add(out0, out0);
            out1 = add(out1, out1);
            const i32 in0 = add(l[i], feedback.under_one(out1)), in1 = add(r[i], feedback.under_one(out0));
            words[w & mask] = pack(limit(add(in0, in0)) >> 1, limit(add(in1, in1)) >> 1);
            l[i] = add(l[i], mul(wet, sub(out0, l[i] >> 2)));
            r[i] = add(r[i], mul(wet, sub(out1, r[i] >> 2)));
        }
        m.heads[0] = h0;
        m.heads[1] = h1;
        m.write[kDiffuseLine] = w;
    }

    // Each side played backwards through overlapping windows, right's between
    // left's. Time is its speed, half to double; a little of it goes round again.
    void back(i32 amount) {
        const i32 drift = control(c[kDrift]);
        const i32 speed = curve(kPitchRatio, c[kTime]);  // Q16: 0.5..2
        // The window fits the line at this speed, near a beat at the tempo.
        u32 beat = bpm_x10 ? 26460000u / bpm_x10 : 22050u;
        const u32 most = (kDiffuseFrames - 256) / (1 + static_cast<u32>(speed >> 16) + 1);
        while (beat > most) beat >>= 1;
        const u32 inc = 0xffffffffu / beat;
        const i32 sway = (wave(lfo(1, 2600000u)) >> 20) * (drift >> 24);
        const i32 run = 256 + (speed >> 8) + (sway >> 12);  // Q8: how fast the delay grows
        // Each head reads from where it is, growing by run a frame, or from 2 frames back past the end of its window.
        for (u32 h = 0; h < 4; ++h) {
            const i32 d = m.heads[h].delay;
            ready_span(kDiffuseLine, d + run, d + static_cast<i32>(kN) * run, false);
            if (wraps(m.heads[h].phase, inc)) ready_span(kDiffuseLine, 512, 512 + static_cast<i32>(kN - 1) * run, false);
        }
        {
#if defined(__bfin__)
            back_raw(amount, inc, run);
#else
            back_frames(amount, inc, run);
#endif
        }
    }
#if defined(__bfin__)
    void back_raw(i32 amount, u32 inc, i32 run) {
        BackRaw a;
        a.words = line[kDiffuseLine];
        a.l = l;
        a.r = r;
        a.w = m.write[kDiffuseLine];
        a.inc = inc;
        a.run = run;
        a.amount = amount;
        a.last0 = m.audio.echo_out[0];
        a.last1 = m.audio.echo_out[1];
        for (u32 h = 0; h < 4; ++h) {
            a.head[2 * h] = m.heads[h].phase;
            a.head[2 * h + 1] = static_cast<u32>(m.heads[h].delay);
        }
        a.feedback = 1229 << 19;  // Gain(1229).under_one
        a.limit = 1431655765;     // limit's two thirds
        a.floor = kMinimum + 1;   // sub's foot
        a.mask = kDiffuseFrames - 1;
        chroma_back_raw(&a);
        for (u32 h = 0; h < 4; ++h) {
            m.heads[h].phase = a.head[2 * h];
            m.heads[h].delay = static_cast<i32>(a.head[2 * h + 1]);
        }
        m.audio.echo_out[0] = a.last0;
        m.audio.echo_out[1] = a.last1;
        m.write[kDiffuseLine] = a.w;
    }
#endif
    // The four heads in locals; left's heads are 0 and 2, right's 1 and 3.
    __attribute__((noinline)) void back_frames(i32 amount, u32 inc, i32 run) {
        const Reader line{this->line[kDiffuseLine], kDiffuseFrames - 1};
        i32* const words = this->line[kDiffuseLine];
        const u32 mask = kDiffuseFrames - 1;
        Gain feedback;
        feedback.set(1229);  // 0.3
        u32 w = m.write[kDiffuseLine];
        i32 last0 = m.audio.echo_out[0], last1 = m.audio.echo_out[1];
        u32 p0 = m.heads[0].phase, p1 = m.heads[1].phase, p2 = m.heads[2].phase, p3 = m.heads[3].phase;
        i32 d0 = m.heads[0].delay, d1 = m.heads[1].delay, d2 = m.heads[2].delay, d3 = m.heads[3].delay;
        for (u32 i = 0; i < kN; ++i, ++w) {
            words[w & mask] = pack(limit(add(l[i], feedback.under_one(last1))), limit(add(r[i], feedback.under_one(last0))));
            // A head's delay runs up from nearly none across its window.
            u32 before = p0;
            p0 += inc;
            d0 = p0 < before ? 512 : d0 + run;
            before = p1;
            p1 += inc;
            d1 = p1 < before ? 512 : d1 + run;
            before = p2;
            p2 += inc;
            d2 = p2 < before ? 512 : d2 + run;
            before = p3;
            p3 += inc;
            d3 = p3 < before ? 512 : d3 + run;
            const i32 sum0 = add(mul(line.tap_left(w, static_cast<u32>(d0), w + 1), window(p0)), mul(line.tap_left(w, static_cast<u32>(d2), w + 1), window(p2)));
            const i32 sum1 = add(mul(line.tap_right(w, static_cast<u32>(d1), w + 1), window(p1)), mul(line.tap_right(w, static_cast<u32>(d3), w + 1), window(p3)));
            last0 = add(sum0, sum0 >> 2);
            last1 = add(sum1, sum1 >> 2);
            l[i] = add(l[i], mul(amount, sub(last0, l[i])));
            r[i] = add(r[i], mul(amount, sub(last1, r[i])));
        }
        m.heads[0].phase = p0;
        m.heads[1].phase = p1;
        m.heads[2].phase = p2;
        m.heads[3].phase = p3;
        m.heads[0].delay = d0;
        m.heads[1].delay = d1;
        m.heads[2].delay = d2;
        m.heads[3].delay = d3;
        m.audio.echo_out[0] = last0;
        m.audio.echo_out[1] = last1;
        m.write[kDiffuseLine] = w;
    }

    void diffusion(u32 effect) {
        const i32 amount = control(c[kDiffusionAmount]), time = control(c[kTime]), drift = control(c[kDrift]);
        const u32 most = (kDiffuseFrames - 4) << 8;
        if (effect == kDusk) {
            const u32 d = note_delay(time, most);
            // Dark and steady; Drift sways it and coarsens it.
            echo(amount, d, d - (d >> 2), 515396076 - mul(drift, 300000000), 21474836, 40000000 + mul(drift, 500000000), static_cast<i32>(~0u << (16 + (static_cast<u32>(drift) >> 28))), mul(drift, 60000000));
        } else if (effect == kTape) {
            const u32 d = note_delay(time, most);
            // Bright and wobbling: its heads a little apart, Drift wearing it down.
            echo(amount, d, d - (d >> 3), 1289000000 - mul(drift, 900000000), 36403663, 170000000 + mul(drift, 800000000), static_cast<i32>(~0u << (16 + (static_cast<u32>(drift) >> 29))), 25000000 + mul(drift, 160000000));
        } else if (effect == kCloud) {
            cloud(amount);
        } else if (effect == kSlice) {
            slice(amount);
        } else {
            back(amount);
        }
    }

    // --- Texture: the last of the chain, on the way out. ---

    // A state-variable filter a side, its two sides a touch apart.
    void filter(i32 f, bool high_pass) {
        Audio& a = m.audio;
        i32* channel[2] = {l, r};
        const i32 q = 1518500250;  // about 0.7
        for (u32 ch = 0; ch < 2; ++ch) {
            i32* x = channel[ch];
            const i32 fc = mul(f, ch ? 2020000000 : kUnit);
            i32 low = a.filter_low[ch], band = a.filter_band[ch];
            for (u32 i = 0; i < kN; ++i) {
                low = add(low, mul(fc, band));
                const i32 high = sub(sub(x[i], low), mul(q, band));
                band = add(band, mul(fc, high));
                x[i] = high_pass ? high : low;
            }
            a.filter_low[ch] = low;
            a.filter_band[ch] = band;
        }
    }

    void press(i32 amount) {
        i32 peak = 0;
        for (u32 i = 0; i < kN; ++i) {
            const i32 a = l[i] < 0 ? ~l[i] : l[i], b = r[i] < 0 ? ~r[i] : r[i];
            if (a > peak) peak = a;
            if (b > peak) peak = b;
        }
        Audio& a = m.audio;
        a.press = peak > a.press ? add(a.press, (peak - a.press) >> 1) : a.press - (a.press >> 8);
        // Levels over -28 dB come down, more as it rises, and it's made up after:
        // the gain is 1 / (1 + 3 amount over / knee), once a block.
        const i32 knee = 85000000;
        const i32 over = a.press > knee ? (a.press - knee) >> 12 : 0;
        const i32 hard = (amount >> 16) * 3;  // Q15: up to 3
        const i32 denominator = (knee >> 12) + ((over >> 3) * (hard >> 3) >> 9);
        const i32 target = static_cast<i32>((static_cast<u32>(knee >> 12) << 14) / static_cast<u32>(denominator)) << 16;  // Q30
        const i32 step = (target - m.ramp[5]) >> 6;
        i32 g = m.ramp[5];
        Gain drive;
        const i32 top = amount > 1610612736 ? (amount - 1610612736) >> 17 : 0;  // over 75% it starts to drive
        drive.set(4096 + top + (amount >> 17));  // its makeup, driving past 75%
        for (u32 i = 0; i < kN; ++i) {
            g += step;
            const i32 x = mul(l[i], g), y = mul(r[i], g);
            l[i] = limit(drive.apply(add(x, x)));
            r[i] = limit(drive.apply(add(y, y)));
        }
        m.ramp[5] = target;
    }

    // A worn cassette: head bump, soft saturation, its top falling away, and
    // left and right wandering against each other as tape does across a head.
    void cass(i32 amount) {
        const u32 slow = lfo(3, 1400000u), quick = lfo(4, 22000000u);
        // In Q8 frames: wow to +-1.5 ms, flutter to +-0.4 ms, and left against right to +-0.7 ms.
        const i32 wow = (wave(slow) >> 16) * (amount >> 20) >> 12, flutter = (wave(quick) >> 16) * (amount >> 22) >> 12;
        const i32 skew = (wander(4, 70) >> 20) * (amount >> 24) >> 5;
        const i32 centre = 30000;  // about 2.7 ms
        const i32 target0 = centre + wow + flutter + skew, target1 = centre + wow - flutter - skew;
        const i32 step[2] = {(target0 - m.ramp[8]) >> 6, (target1 - m.ramp[9]) >> 6};
        Gain drive;
        drive.set(4096 + (amount >> 20));
        const i32 loss = 1900000000 - mul(amount, 1500000000);
        const i32 hiss = 13 - static_cast<i32>(static_cast<u32>(amount) >> 29);
        // Now and then, near the top of the control, the tape drops out on one side.
        const u32 chance = amount > 1717986918 ? (static_cast<u32>(amount) - 1717986918u) >> 20 : 0;
        if ((random() & 0xffff) < chance) m.drop[random() & 1] = 400 + (random() & 1023);
        ready_ramps(kTextureLine, m.ramp + 8, step, 2, false);
        {
#if defined(__bfin__)
            CassRaw a;
            a.words = line[kTextureLine];
            a.l = l;
            a.r = r;
            a.w = m.write[kTextureLine];
            a.d[0] = m.ramp[8];
            a.d[1] = m.ramp[9];
            a.step[0] = step[0];
            a.step[1] = step[1];
            a.bump[0] = m.audio.tape_bump[0];
            a.bump[1] = m.audio.tape_bump[1];
            a.loss[0] = m.audio.tape_loss[0];
            a.loss[1] = m.audio.tape_loss[1];
            a.noise = s.noise;
            a.drop[0] = m.drop[0];
            a.drop[1] = m.drop[1];
            a.drive_q12 = drive.q12;
            a.drive_limit = drive.limit;
            a.loss_pole = loss;
            a.hiss_shift = hiss + 13;
            a.floor = kMinimum + 1;
            a.top = kMaximum;
            a.bottom = kMinimum;
            a.mask = kTextureFrames - 1;
            a.bump_pole = 30379526;
            chroma_cass_raw(&a);
            m.audio.tape_bump[0] = a.bump[0];
            m.audio.tape_bump[1] = a.bump[1];
            m.audio.tape_loss[0] = a.loss[0];
            m.audio.tape_loss[1] = a.loss[1];
            s.noise = a.noise;
            m.drop[0] = a.drop[0];
            m.drop[1] = a.drop[1];
            m.write[kTextureLine] = a.w;
#else
            cass_frames(step, drive, loss, hiss);
#endif
        }
        m.ramp[8] = target0;
        m.ramp[9] = target1;
    }
    __attribute__((noinline)) void cass_frames(const i32* step, const Gain& drive, i32 loss, i32 hiss) {
        const Reader line{this->line[kTextureLine], kTextureFrames - 1};
        const u32 mask = kTextureFrames - 1;
        const i32 bump = 30379526;  // 100 Hz
        const i32 step0 = step[0], step1 = step[1];
        Audio& a = m.audio;
        u32 w = m.write[kTextureLine];
        i32 d0 = m.ramp[8], d1 = m.ramp[9];
        i32 loss0 = a.tape_loss[0], loss1 = a.tape_loss[1], bump0 = a.tape_bump[0], bump1 = a.tape_bump[1];
        for (u32 i = 0; i < kN; ++i, ++w) {
            this->line[kTextureLine][w & mask] = pack(l[i], r[i]);
            d0 += step0;
            d1 += step1;
            const i32 x = line.tap_left(w, static_cast<u32>(d0), w + 1), y = line.tap_right(w, static_cast<u32>(d1), w + 1);
            bump0 = add(bump0, mul(bump, sub(x, bump0)));
            bump1 = add(bump1, mul(bump, sub(y, bump1)));
            const i32 u = gentle(drive.apply(add(x, bump0 >> 3))), v = gentle(drive.apply(add(y, bump1 >> 3)));
            loss0 = add(loss0, mul(loss, sub(u, loss0)));
            loss1 = add(loss1, mul(loss, sub(v, loss1)));
            const i32 grain = noise() >> (hiss + 13);
            l[i] = add(loss0, grain);
            r[i] = sub(loss1, grain);
            if (m.drop[0]) {
                --m.drop[0];
                l[i] >>= 3;
            }
            if (m.drop[1]) {
                --m.drop[1];
                r[i] >>= 3;
            }
        }
        a.tape_loss[0] = loss0;
        a.tape_loss[1] = loss1;
        a.tape_bump[0] = bump0;
        a.tape_bump[1] = bump1;
        m.write[kTextureLine] = w;
    }

    // A motor in need of service: every so often it sags, the pitch dropping and
    // the level with it, the two sides out of step.
    void worn(i32 amount) {
        // About 0.4 to 1.1 sags a second; to about 7 ms of the delay and half the level.
        const u32 phase = lfo(3, 2500000u + (static_cast<u32>(amount) >> 10));
        const i32 flutter = (wave(lfo(4, 18000000u)) >> 16) * (amount >> 22) >> 12;
        i32 step[4];
        for (u32 ch = 0; ch < 2; ++ch) {
            // A sag: a sharp fall over the first part of a cycle, a slower recovery.
            const u32 p = phase + (ch ? 0x70000000u : 0);
            const i32 sag = p < 0x30000000u ? static_cast<i32>((p >> 13) / 3) : static_cast<i32>((~p >> 13) / 13);  // 0..32767
            const i32 depth = sag * (amount >> 16) >> 15;
            const i32 delay = 30000 + flutter + (depth * 2400 >> 10);
            const i32 gain = kUnit - (depth << 15);
            step[ch] = (delay - m.ramp[8 + ch]) >> 6;
            step[2 + ch] = (gain >> 6) - (m.ramp[6 + ch] >> 6);
        }
        ready_ramps(kTextureLine, m.ramp + 8, step, 2, false);
        worn_frames(step);
    }
    __attribute__((noinline)) void worn_frames(const i32* step) {
        const Reader line{this->line[kTextureLine], kTextureFrames - 1};
        const u32 mask = kTextureFrames - 1;
        u32 w = m.write[kTextureLine];
        const i32 step0 = step[0], step1 = step[1], step2 = step[2], step3 = step[3];
        i32 d0 = m.ramp[8], d1 = m.ramp[9], g0 = m.ramp[6], g1 = m.ramp[7];
        for (u32 i = 0; i < kN; ++i, ++w) {
            this->line[kTextureLine][w & mask] = pack(l[i], r[i]);
            d0 += step0;
            d1 += step1;
            g0 += step2;
            g1 += step3;
            l[i] = mul(line.tap_left(w, static_cast<u32>(d0), w + 1), g0);
            r[i] = mul(line.tap_right(w, static_cast<u32>(d1), w + 1), g1);
        }
        m.ramp[8] = d0;
        m.ramp[9] = d1;
        m.ramp[6] = g0;
        m.ramp[7] = g1;
        m.write[kTextureLine] = w;
    }

    // Radio, more of it as the control rises: static over what's playing,
    // then a coarser signal, then packets dropping on one side and the other.
    void radio(i32 amount) {
        i32 peak = 0;
        for (u32 i = 0; i < kN; ++i) {
            const i32 a = l[i] < 0 ? ~l[i] : l[i], b = r[i] < 0 ? ~r[i] : r[i];
            if (a > peak) peak = a;
            if (b > peak) peak = b;
        }
        Audio& a = m.audio;
        a.radio_level = peak > a.radio_level ? peak : a.radio_level - (a.radio_level >> 6);
        const u32 stage = static_cast<u32>(amount) >> 28;  // 0..7
        const u32 hold = stage < 2 ? 1 : 1u << (stage - 1);
        const u32 keep = ~((1u << (stage + 8)) - 1) << 8;
        const i32 static_level = mul(a.radio_level, mul(amount, kQuarter >> 1));
        if (amount > kHalf && (random() & 0x3ff) < static_cast<u32>(amount) >> 25) m.drop[random() & 1] = 256 + (random() & 2047);
        u32 count = m.hold_count;
        i32 held0 = a.crush[0], held1 = a.crush[1];
        for (u32 i = 0; i < kN; ++i) {
            if (++count >= hold) {
                count = 0;
                held0 = static_cast<i32>(static_cast<u32>(l[i]) & keep);
                held1 = static_cast<i32>(static_cast<u32>(r[i]) & keep);
            }
            const i32 x = add(held0, mul(noise(), static_level)), y = add(held1, mul(noise(), static_level));
            l[i] = add(l[i], mul(amount, sub(x, l[i])));
            r[i] = add(r[i], mul(amount, sub(y, r[i])));
            if (m.drop[0]) {
                --m.drop[0];
                l[i] >>= 4;
            }
            if (m.drop[1]) {
                --m.drop[1];
                r[i] >>= 4;
            }
        }
        a.crush[0] = held0;
        a.crush[1] = held1;
        m.hold_count = count;
    }

    void texture(u32 effect) {
        const i32 amount = control(c[kTextureAmount]);
        if (effect == kBalance) {
            // At the centre it passes all; left cuts highs, right cuts lows.
            if (amount < kHalf - 42949672) filter(curve(kCutoff, kUnit - mul(kHalf - amount, kUnit) - mul(kHalf - amount, 1288490189)), false);
            else if (amount > kHalf + 42949672) filter(curve(kCutoff, add(mul(amount - kHalf, kUnit), mul(amount - kHalf, 429496730))), true);
        } else if (effect == kLowPass) {
            filter(curve(kCutoff, add(644245094, mul(amount, 1503238553))), false);
        } else if (effect == kHighPass) {
            filter(curve(kCutoff, add(322122547, mul(amount, 1503238553))), true);
        } else if (effect == kPress) {
            press(amount);
        } else if (effect == kCass) {
            cass(amount);
        } else if (effect == kWorn) {
            worn(amount);
        } else {
            radio(amount);
        }
    }

    // One module for a block: its fade in, once it has waited for the new
    // effect, against what came in, so nothing clicks.
    void run(u32 which, u32 wanted) {
        Module& module = m.module[which];
        module.wanted = wanted;
        if (module.playing != module.wanted) {
            // Out first: the module falls silent to dry at once, then waits.
            module.playing = module.wanted;
            module.gain = 0;
            module.cleared = 0;
            clear_state(which);
        }
        const u32 frames = kFrames[which];
        // One module waits at a time, a block for each 8,192 frames of its line, as
        // when it cleared them: nothing is cleared now, but each effect starts when it did.
        if (module.cleared < frames && module.playing && !clearing) {
            clearing = true;
            // Every effect reads only what it has written (its Book says what that is), Cloud too:
            // nothing is cleared, which on the OP-1 Field cost a block 13 KiB of stores to memory out of the cache.
            module.cleared = module.cleared + kClearChunk < frames ? module.cleared + kClearChunk : frames;
            return;
        }
        if (!module.playing || module.cleared < frames) return;
        i32 dry_l[kN], dry_r[kN];
        const bool fading = module.gain < 0x80000000u;  // all the way: it once stopped at 7/8, and stepped the rest in one sample
        if (fading)
            for (u32 i = 0; i < kN; ++i) {
                dry_l[i] = l[i];
                dry_r[i] = r[i];
            }
        const u32 before = which != kCharacter ? line_count(which - 1) : 0;
        if (which == kCharacter) character(module.playing);
        else if (which == kMovement) movement(module.playing);
        else if (which == kDiffusion) diffusion(module.playing);
        else texture(module.playing);
        if (which != kCharacter) {
            stamp(which - 1, before);
            settle(which - 1);
        }
        if (fading) {
            const u32 half = 1u << 30;  // the second half of the count is the fade
            const i32 from = module.gain < half ? 0 : static_cast<i32>((module.gain - half) << 1);
            module.gain += kFadeStep;
            const i32 to = module.gain < half ? 0 : module.gain >= 0x80000000u ? kUnit : static_cast<i32>((module.gain - half) << 1);
            const i32 step = (to >> 6) - (from >> 6);
            i32 g = from;
            for (u32 i = 0; i < kN; ++i) {
                g += step;
                l[i] = blend(dry_l[i], l[i], g);
                r[i] = blend(dry_r[i], r[i], g);
            }
        }
    }

    // A line's Book after a block: what it has now written, and the falls it can
    // no longer reach back to forgotten.
    void settle(u32 k) {
        Book& book = m.book[k];
        const bool cloud = k == kDiffuseLine && m.module[kDiffusion].playing == kCloud;
        const u32 count = cloud ? 0u - m.cloud_at : m.write[k], whole = cloud ? kCloudSteps : kLineFrames[k];
        if (book.written < whole) book.written = count < whole ? count : whole;
        u32 gone = 0;
        while (gone < book.falls && count - book.at[gone] >= whole) ++gone;
        if (!gone) return;
        for (u32 f = gone; f < book.falls; ++f) {
            book.at[f - gone] = book.at[f];
            book.by[f - gone] = book.by[f];
        }
        book.falls -= gone;
    }

    static void fill(opxy::u32* level, u32 words) { fill_with(level, words, kNever); }

    // A new effect starts from nothing but its own defaults.
    void clear_state(u32 which) {
        Audio& a = m.audio;
        i32* first = nullptr;
        u32 count = 0;
        if (which == kCharacter) {
            first = a.split;
            count = static_cast<u32>(a.swirl[0][0] - a.split);
        } else if (which == kMovement) {
            first = a.swirl[0][0];
            count = static_cast<u32>(a.echo_low - a.swirl[0][0]);
        } else if (which == kDiffusion) {
            first = a.echo_low;
            count = static_cast<u32>(a.filter_low - a.echo_low);
        } else {
            first = a.filter_low;
            count = static_cast<u32>(reinterpret_cast<i32*>(&a + 1) - a.filter_low);
        }
        for (u32 i = 0; i < count; ++i) first[i] = 0;
        if (which != kCharacter) {
            m.book[which - 1] = Book();
            // Nothing written yet: every block never written, the level where it starts.
            m.level[which - 1] = 0;
            fill(which == kMovement ? m.move_level : which == kDiffusion ? m.diffuse_level : m.texture_level, kLineFrames[which - 1] / 256);
            if (which == kDiffusion) fill(m.cloud_level, 16 * kCloudBlocks / 4);
        }
        // The values each effect starts its ramps and heads from.
        if (which == kCharacter) {
            m.ramp[0] = kHalf;
            m.swell_open = 0;
            m.swell_gain[0] = m.swell_gain[1] = 0;
        } else if (which == kMovement) {
            m.ramp[1] = m.ramp[2] = 16384;
            m.pitch_phase[0] = m.pitch_phase[1] = 0;
            m.write[kMoveLine] = 0;
        } else if (which == kDiffusion) {
            m.ramp[3] = m.ramp[4] = 44100;
            m.cloud_size = curve(kCloudSize, control(c[kTime]));
            m.cloud_at = 0;
            m.last_time = control(c[kTime]);
            m.bend = 0;
            // Half a window apart on a side, the right's falling between the left's.
            static const u32 kStart[4] = {0, 0x40000000u, 0x80000000u, 0xc0000000u};
            for (u32 h = 0; h < 4; ++h) {
                m.heads[h].phase = kStart[h];
                m.heads[h].delay = 16384;
                m.heads[h].delta = 0;
                m.heads[h].left = m.heads[h].right = kHalf;
            }
            m.write[kDiffuseLine] = 0;
        } else {
            m.ramp[5] = kHalf;
            m.ramp[6] = m.ramp[7] = kUnit;
            m.ramp[8] = m.ramp[9] = 30000;
            m.drop[0] = m.drop[1] = 0;
            m.hold_count = 0;
            m.write[kTextureLine] = 0;
        }
    }
};
}

namespace {
// Whether an effect writes its module's line.
bool lined(u32 which, u32 effect) {
    if (which == kMovement) return effect == kTwin || effect == kVibe || effect == kPitch;
    if (which == kDiffusion) return effect != 0;
    return effect == kCass || effect == kWorn;
}
// Lowers everything the box holds by `by` bits, as its working level falls: all
// of Audio at once, and each line as it's read. Its Book notes the fall, and its
// reads lower each frame written before it until it has all been written over:
// lowering a whole line at once, 81,920 words, would cost more than a block.
__attribute__((noinline)) void lower(Memory& m, u32 by) {
    i32* held = reinterpret_cast<i32*>(&m.audio);
    for (u32 i = 0; i < sizeof(Audio) / 4; ++i) held[i] >>= by;
    for (u32 k = kMovement; k <= kTexture; ++k) {
        const Module& module = m.module[k];
        Book& book = m.book[k - 1];
        if (!lined(k, module.playing) || !book.written) continue;  // nothing written yet: nothing to lower
        const u32 count = k == kDiffusion && module.playing == kCloud ? 0u - m.cloud_at : m.write[k - 1];
        u32& level = m.level[k - 1];
        const bool cloud_now = k == kDiffusion && module.playing == kCloud;
        if (book.falls == kFalls) {
            // Never: the level falls at most kFalls times. Were it to, the newest fall would take this one too, so
            // the blocks written since that fall would stay as they are: they stand at the new level.
            book.by[kFalls - 1] = static_cast<opxy::u8>(book.by[kFalls - 1] + by);
            opxy::u8* blocks = reinterpret_cast<opxy::u8*>(cloud_now ? m.cloud_level : k == kMovement ? m.move_level : k == kDiffusion ? m.diffuse_level : m.texture_level);
            const u32 n = cloud_now ? 16 * kCloudBlocks : kLineFrames[k - 1] / 64;
            for (u32 i = 0; i < n; ++i)
                if (blocks[i] == level) blocks[i] = static_cast<opxy::u8>(level + by);
            level += by;
            continue;
        }
        book.at[book.falls] = count;
        book.by[book.falls] = static_cast<opxy::u8>(by);
        ++book.falls;
        level += by;
    }
}
}

void initialize(State& state) {
    // An engine reset runs this again: the buffer's old contents are now unwritten.
    const i32 last[2] = {state.last[0], state.last[1]};
    state = State();
    state.last[0] = last[0];
    state.last[1] = last[1];
    state.noise = 22222;
    state.lift = 20;
}

void process(State& state, opxy::Buffer buffer, const opxy::Transport& transport, opxy::Channel left,
             opxy::Channel right, opxy::Parameters parameters) {
    if (!buffer.words || buffer.count < kBufferWords) {
        for (unsigned i = 0; i < kN; ++i) left[i] = right[i] = 0;
        return;
    }
    Memory& m = *reinterpret_cast<Memory*>(buffer.words);
    i32* const lines = buffer.words + kMemoryWords;
    const bool fresh = !state.ready;
    if (!state.ready) {
        for (u32 i = 0; i < kMemoryWords; ++i) buffer.words[i] = 0;
        for (u32 i = 0; i < 8; ++i) state.smooth[i] = control(parameters[i]);
        state.ready = 1;
    }
    for (u32 i = 0; i < 8; ++i) state.smooth[i] += (control(parameters[i]) - state.smooth[i]) >> 2;

    // The box works at one level whatever the send's: the input is lifted so its
    // loudest so far sits near -12 dBFS, and the output lowered as much. It only
    // ever falls, as louder input arrives, and what the box holds falls with it.
    u32 peak = 0;
    for (unsigned i = 0; i < kN; ++i) {
        const u32 a = left[i] < 0 ? 0u - static_cast<u32>(left[i]) : static_cast<u32>(left[i]);
        const u32 b = right[i] < 0 ? 0u - static_cast<u32>(right[i]) : static_cast<u32>(right[i]);
        if (a > peak) peak = a;
        if (b > peak) peak = b;
    }
    if ((!state.heard && peak) || (state.lift && (peak >> (30 - state.lift)))) {
        u32 fit = 0;
        // peak << (fit + 1) <= 2^29, without the shift, which wraps a full-scale peak (2^31) to 0.
        while (fit < state.lift && peak <= (0x10000000u >> fit)) ++fit;
        if (state.heard && fit < state.lift) lower(m, state.lift - fit);
        state.lift = fit;
        state.heard = 1;
    }
    const u32 lift = state.lift;
    for (unsigned i = 0; i < kN; ++i) {
        left[i] <<= lift;
        right[i] <<= lift;
    }

    Box box{state, m, {lines, lines + kMoveFrames, lines + kMoveFrames + kDiffuseFrames}, left, right, state.smooth, transport.bpm_x10, false};
    for (u32 k = 0; k < 4; ++k) {
        const u32 picked = choice(parameters[kCharacterChoice + k], kChoices[k]);
        box.run(k, picked + 1 == kChoices[k] ? 0 : picked + 1);
    }

    // Out through a soft limit, and held within half scale.
#if defined(__bfin__)
    OutRaw out_left = {left, lift, 1431655765, kHalf, -kHalf}, out_right = {right, lift, 1431655765, kHalf, -kHalf};
    chroma_out_raw(&out_left);
    chroma_out_raw(&out_right);
#else
    for (unsigned i = 0; i < kN; ++i) {
        const i32 a = limit(left[i]), b = limit(right[i]);
        left[i] = (a > kHalf ? kHalf : a < -kHalf ? -kHalf : a) >> lift;
        right[i] = (b > kHalf ? kHalf : b < -kHalf ? -kHalf : b) >> lift;
    }
#endif
    // The first block after an engine reset fades out what it cut.
    if (state.last[0] | state.last[1]) {
        if (fresh)
            for (unsigned i = 0; i < kN; ++i) {
                const i32 fade = static_cast<i32>(kN - i) * (0x7fffffff / kN);
                left[i] = add(left[i], mul(state.last[0], fade));
                right[i] = add(right[i], mul(state.last[1], fade));
            }
    }
    state.last[0] = left[kN - 1];
    state.last[1] = right[kN - 1];
}
}

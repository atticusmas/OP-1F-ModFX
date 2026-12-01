// shot.cpp - an effect's OP-1 Field page, drawn by the pack's own frame function on Linux, saved as PNG files.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Max Mockett
//
// Built by tests/run.sh, in Docker, as parity.cpp is. The base's paint functions draw into tests/host_base.h's
// canvas, in the base's own font. The page runs as on the unit: the frame function every 16 ms, keys and knobs
// through the input function. Writes, into the folder it is given:
//   <effect>-page1.png      a preset, a knob of page 1 just turned
//   <effect>-page2.png      shift held: page 2
//   <effect>-row.png        a knob clicked: the shift row, a choice just turned
//   <effect>-mix.png        then shift: the send level and the preset
//   <effect>-off.png        the effect switched off
//   <effect>-<preset>.png   each preset at rest
// and checks that the page drawn frame by frame onto the display's two held pictures shows what the screen code
// drew, as the page drawn whole does.

#include EFFECT_PACK
#include "host_base.h"

#include <vector>

extern "C" const Op1fCard FX_CARD = {};

using op1f_effect::u32;
typedef op1f_effect::Page<FX_TYPE> FxPageT;
typedef op1f_effect::Pack<FX_TYPE> FxPackT;

// ---------------------------------------------------------------- PNG, uncompressed
static u32 crc_table[256];
static u32 crc(const unsigned char* p, size_t n, u32 c = 0xffffffffu) {
    if (!crc_table[1])
        for (u32 i = 0; i < 256; ++i) { u32 v = i; for (int k = 0; k < 8; ++k) v = v & 1 ? 0xedb88320u ^ (v >> 1) : v >> 1; crc_table[i] = v; }
    for (size_t i = 0; i < n; ++i) c = crc_table[(c ^ p[i]) & 255] ^ (c >> 8);
    return c;
}
static void be32(std::vector<unsigned char>& o, u32 v) { for (int s = 24; s >= 0; s -= 8) o.push_back(static_cast<unsigned char>(v >> s)); }
static void chunk(FILE* f, const char* type, const std::vector<unsigned char>& data) {
    std::vector<unsigned char> o;
    be32(o, static_cast<u32>(data.size()));
    o.insert(o.end(), type, type + 4);
    o.insert(o.end(), data.begin(), data.end());
    be32(o, crc(o.data() + 4, o.size() - 4) ^ 0xffffffffu);
    std::fwrite(o.data(), 1, o.size(), f);
}
static void save(const char* dir, const char* name, const unsigned short* px) {
    char path[512];
    std::snprintf(path, sizeof path, "%s/%s.png", dir, name);
    FILE* f = std::fopen(path, "wb");
    if (!f) { std::printf("cannot write %s\n", path); std::exit(1); }
    static const unsigned char sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    std::fwrite(sig, 1, 8, f);
    std::vector<unsigned char> h;
    be32(h, host::W); be32(h, host::H);
    h.push_back(8); h.push_back(2); h.push_back(0); h.push_back(0); h.push_back(0);
    chunk(f, "IHDR", h);
    std::vector<unsigned char> raw;
    for (int y = 0; y < host::H; ++y) {
        raw.push_back(0);
        for (int x = 0; x < host::W; ++x) {
            const unsigned short v = px[y * host::W + x];
            raw.push_back(static_cast<unsigned char>(((v >> 11) & 31) * 255 / 31));
            raw.push_back(static_cast<unsigned char>(((v >> 5) & 63) * 255 / 63));
            raw.push_back(static_cast<unsigned char>((v & 31) * 255 / 31));
        }
    }
    std::vector<unsigned char> z;
    z.push_back(0x78); z.push_back(0x01);
    u32 a = 1, b = 0;
    for (unsigned char c : raw) { a = (a + c) % 65521u; b = (b + a) % 65521u; }
    for (size_t at = 0; at < raw.size(); at += 65535) {
        const size_t n = std::min<size_t>(65535, raw.size() - at);
        z.push_back(at + n == raw.size() ? 1 : 0);
        z.push_back(static_cast<unsigned char>(n)); z.push_back(static_cast<unsigned char>(n >> 8));
        z.push_back(static_cast<unsigned char>(~n)); z.push_back(static_cast<unsigned char>(~n >> 8));
        z.insert(z.end(), raw.begin() + static_cast<long>(at), raw.begin() + static_cast<long>(at + n));
    }
    be32(z, (b << 16) | a);
    chunk(f, "IDAT", z);
    chunk(f, "IEND", std::vector<unsigned char>());
    std::fclose(f);
}

// ---------------------------------------------------------------- the unit's side
static unsigned short pictures[2][host::W * host::H];
static Op1fFrameHeld now;
static unsigned frame_count = 0;
static bool hold = false;

// One frame of the display: the canvas is the picture of two frames before when the page holds it, else cleared.
static void step(unsigned shift = 0) {
    std::memset(&now, 0, sizeof now);
    now.frame.bytes = sizeof now;
    now.frame.frame = frame_count;
    now.frame.ms = frame_count * 16u;
    now.frame.shift = shift;
    now.frame.page = &FX_CARD;
    now.picture = frame_count & 1u;
    now.held = hold && frame_count >= 2 ? 1u : 0u;
    unsigned short* canvas = pictures[now.picture];
    if (!now.held) std::memset(canvas, 0, sizeof pictures[0]);
    now.frame.canvas = canvas;
    FxPageT::run(&now.frame);
    ++frame_count;
}
static const unsigned short* shown() { return pictures[(frame_count - 1) & 1u]; }

static int turn(unsigned key, int detents, unsigned shift = 0) {
    Op1fInput e;
    std::memset(&e, 0, sizeof e);
    e.bytes = sizeof e; e.what = OP1F_TURN; e.key = key; e.turn = detents * 1024; e.shift = shift; e.mine = 1;
    const int took = FxPageT::input(&e);
    if (!took && key < 4) {                                  // page 1: the unit turns the effect's own value
        int& v = host::values[0][key];
        v = std::max(0, std::min(32767, v + detents * 328));
    }
    return took;
}
static void click() {
    Op1fInput e;
    std::memset(&e, 0, sizeof e);
    e.bytes = sizeof e; e.what = OP1F_DOWN; e.key = op1f_effect::KEY_CLICK; e.mine = 1;
    FxPageT::input(&e);
}
static void set_preset(u32 p) {
    for (u32 j = 0; j < 4; ++j) host::values[0][j] = FX_NS::fxdata::presets[p].page[j];
    for (u32 j = 0; j < 4; ++j) FxPackT::rows[0][op1f_effect::PAGE2 + j] = FX_NS::fxdata::presets[p].page[4 + j];
}

// The frame-by-frame page against what the screen code drew: below the legend, the drawn frame with the texts.
static int differ_from_drawn() {
    static unsigned short expect[host::W * host::H];
    std::memcpy(expect, FxPageT::host.pixels(), sizeof expect);
    FxPageT::texts(expect);
    int n = 0;
    for (int k = field_screen::BAND * host::W; k < host::W * host::H; ++k) n += expect[k] != shown()[k];
    return n;
}

int main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : ".";
    const char* fx = FX_TYPE::name();
    char name[96];
    host::quiet_log = true;
    FxPageT::shown(0, OP1F_SHOWN_UP);
    step();                                                  // the defaults, and the stand-in page
    set_preset(0);
    int frames = 0;
    while (!FxPageT::host.ready()) { step(); ++frames; }
    std::printf("%s: the still artwork drawn in %d frames\n", fx, frames);
    for (int f = 0; f < 90; ++f) step();

    turn(2, 3);
    for (int f = 0; f < 4; ++f) step();
    std::snprintf(name, sizeof name, "%s-page1", fx); save(dir, name, shown());

    turn(1, 2, 1);
    for (int f = 0; f < 4; ++f) step(1);
    std::snprintf(name, sizeof name, "%s-page2", fx); save(dir, name, shown());

    click();
    turn(1, 1);
    for (int f = 0; f < 4; ++f) step();
    std::snprintf(name, sizeof name, "%s-row", fx); save(dir, name, shown());

    turn(1, 1, 1);
    for (int f = 0; f < 4; ++f) step(1);
    std::snprintf(name, sizeof name, "%s-mix", fx); save(dir, name, shown());
    const u32 picked = FxPageT::preset_index[0];
    click();
    for (int f = 0; f < 4; ++f) step();
    std::printf("%s: the preset turned on the page: %s, its page 1 handed to the unit as %d %d %d %d\n", fx,
                FX_TYPE::preset_name(picked), host::values[0][0], host::values[0][1], host::values[0][2], host::values[0][3]);

    FxPageT::shown(0, OP1F_SHOWN_UP | OP1F_SHOWN_OFF);
    for (int f = 0; f < 4; ++f) step();
    std::snprintf(name, sizeof name, "%s-off", fx); save(dir, name, shown());
    FxPageT::shown(0, OP1F_SHOWN_UP);

    for (u32 p = 0; p < FX_NS::fxdata::preset_count; ++p) {
        set_preset(p);
        for (int f = 0; f < 120; ++f) step();
        std::snprintf(name, sizeof name, "%s-%s", fx, FX_NS::fxdata::presets[p].name);
        save(dir, name, shown());
    }

    // Held pictures: the page draws only what changed onto the picture of two frames before.
    set_preset(0);
    for (int f = 0; f < 10; ++f) step();
    hold = true;
    int worst = 0;
    long changed = 0;
    static unsigned short last[host::W * host::H];
    for (int f = 0; f < 240; ++f) {
        if (f == 60) turn(0, 5);
        if (f == 120) { click(); turn(2, 1); }
        if (f == 180) set_preset(1 % FX_NS::fxdata::preset_count);
        std::memcpy(last, shown(), sizeof last);
        step(f >= 150 && f < 170 ? 1u : 0u);
        worst = std::max(worst, differ_from_drawn());
        for (int k = 0; k < host::W * host::H; ++k) changed += last[k] != shown()[k];
    }
    std::printf("%s: held pictures, 240 frames: at most %d pixels differ from the frame the screen code drew; "
                "%ld pixels change a frame on average\n", fx, worst, changed / 240);
    if (worst) { std::printf("FAIL: the held page differs from what was drawn\n"); return 1; }
    std::printf("%s: wrote page1, page2, row, mix, off and every preset\n", fx);
    return 0;
}

// lint/pack.cpp - Lint, the OP-XY's 1970s effects box, as an open-field effect for the OP-1 Field.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Max Mockett
//
// Lint's own code (src/: fx.cpp, display.cpp and their headers, as released in ModFX v1.9.3) runs unchanged;
// common/effect_pack.h and effect_page.h are the OP-1 Field around it. This file gives them Lint: its controls, and
// how its OP-XY screen's greys become colours on the OP-1 Field: a warm chassis in cream and brass on dark brown, each
// section's nameplate in its knob's colour (dust blue, phase gold, echo grey, spring orange, as the OP-XY gave them
// their encoders' greys), an amber lamp, steel springs, a brown tape and red patch cables.

#include "effect_page.h"
#include "src/core.h"
#include "src/display.h"
#include "src/panel.h"
#include "art.h"
#include "fx_data.h"

// The OP-XY's adapter declares the effect's display function; here it is declared as display.cpp defines it.
namespace lint { void display(DisplayState& state, const opxy::draw::Input& input, Frame& frame); }

extern "C" const Op1fCard op1f_card_lint OP1F_NAMED("op1f_card_lint");

namespace {
using op1f_effect::i32;
using op1f_effect::u32;
using field_screen::Controls;
using field_screen::mix;

// a grey through a ramp of (grey, colour) stops
struct Stop { unsigned char g; u32 rgb; };
template <int N>
u32 ramp(const Stop (&s)[N], u32 g) {
    if (g <= s[0].g) return s[0].rgb;
    for (int k = 1; k < N; ++k)
        if (g <= s[k].g) return mix(s[k - 1].rgb, s[k].rgb, static_cast<i32>((g - s[k - 1].g) * 256u / (s[k].g - s[k - 1].g)));
    return s[N - 1].rgb;
}
const Stop CREAM[] = {{0, 0x120D0A}, {40, 0x2A1F17}, {90, 0x5E4B38}, {140, 0x9A8164}, {180, 0xCDB48C}, {235, 0xF4E6C4}, {255, 0xFFF4DC}};
const Stop GLOW[] = {{0, 0x1A0A04}, {60, 0x5A2408}, {130, 0xC2560E}, {190, 0xFF9A2E}, {240, 0xFFD58A}, {255, 0xFFF0C8}};
const Stop STEEL[] = {{0, 0x0C1014}, {110, 0x5C6E7E}, {180, 0x9FB6C8}, {255, 0xE6F2FA}};
const Stop TAPE[] = {{0, 0x140A04}, {120, 0x6B3F1E}, {180, 0x9C6232}, {255, 0xE0B080}};
const Stop CABLE[] = {{0, 0x1A0605}, {120, 0x8E2A22}, {180, 0xD8483A}, {255, 0xFF9C8C}};
const u32 KNOB_COLOUR[4] = {0x4A7FC4, 0xD8A54A, 0xB8BCC2, 0xF06A28};

bool between(int n, int a, int b) { return n >= a && n <= b; }

struct Spec {
    // the artwork (tools/make_art.py)
    static const unsigned art_items = lint::art::item_count;
    static constexpr const lint::art::Item* items = lint::art::items;
    static constexpr const short* xy = lint::art::xy;
    static const int q = lint::art::q;
    static const unsigned char none = lint::art::none;
    static const unsigned palette_count = lint::art::palette_count;
    static constexpr const lint::art::Shade* palette = lint::art::palette;
    static const unsigned text_count = lint::art::text_count;
    static constexpr const lint::art::Slot* texts = lint::art::texts;
    static const u32 background = 0x120D0A;

    // The OP-XY header's bars: the legend band stands in for them.
    static bool skip(u32 node) { return node >= lint::panel::kNodeBars && node < lint::panel::kNodeBars + 8; }

    static u32 colour(int node, u32 item, u32 grey, bool stroke) {
        (void)item;
        using namespace lint::panel;
        if (node >= static_cast<int>(kNodePlaques) && node < static_cast<int>(kNodePlaques) + 4)   // the nameplates
            return mix(0x120D0A, KNOB_COLOUR[node - kNodePlaques], static_cast<i32>(grey < 40 ? 70 : 140 + grey / 3));
        if (between(node, kNodeSpring0, kNodeSpring2) || between(node, kNodeTank0, kNodeTank3)) return ramp(STEEL, grey);
        if (node == kNodeGlow || between(node, kNodeLamp0, kNodeLamp11) || node == kNodeRays) return ramp(GLOW, grey);
        if (node == kNodeTape) return ramp(TAPE, grey);
        if (between(node, kNodeLoop0, kNodeLoop1) || between(node, kNodeJumpers, kNodeTape2 - 1)) return ramp(CABLE, grey);
        if (!stroke && grey < 40) return ramp(CREAM, grey);                       // the chassis's dark
        return ramp(CREAM, grey);
    }
    static u32 text_colour(u32 slot, u32 grey) { (void)slot; return ramp(CREAM, grey < 180 ? 200 : grey); }

    // Which controls move a node, for the knobs' tints (display.cpp's notes).
    static Controls controls(u32 node) {
        using namespace lint::panel;
        const int n = static_cast<int>(node);
        Controls c = {16, 16};
        if (n == kNodeTape || between(n, kNodeDust0, kNodeDust10) || between(n, 5, 12) || n == kNodeWearMark) c.a = 0;   // dust
        else if (n == kNodeGlow || between(n, kNodeLamp0, kNodeLamp11) || n == kNodeRays) c.a = 1;                  // phase
        else if (between(n, kNodeRepeats, kNodeRepeats + 5) || between(n, kNodeMadness0, kNodeMadness1)) c.a = 2;    // echo
        else if (between(n, kNodeSpring0, kNodeSpring2) || between(n, kNodeTank0, kNodeTank3)) { c.a = 3; c.b = 7; } // spring, tone
        else if (between(n, kNodeTape2, kNodeTape2Screw1)) c.a = 4;                                                  // tape 2
        else if (n == kNodeRateMark) c.a = 5;                                                                        // rate
        else if (n == kNodeArm || n == kNodeRecord || n == kNodePlay || between(n, kNodeEcho0, kNodeEcho10)) c.a = 6;   // time
        else if (between(n, kNodePlaques, kNodePlaques + 3) || between(n, kNodeRivets, kNodeRivets + 7)) c.a = 8;    // order
        else if (between(n, kNodeSine, kNodeSquare)) { c.a = 9; c.b = 11; }                                          // shape, wobble
        else if (between(n, kNodeLoop0, kNodeLoop1) || between(n, kNodeJumpers, kNodeTape2 - 1)) c.a = 10;          // loop
        return c;
    }
};

struct LintFx {
    typedef lint::State State;
    typedef lint::DisplayState DisplayState;
    typedef lint::Frame Frame;
    typedef ::Spec Spec;
    static const u32 buffer_words = lint::kBufferWords;
    static void initialize(State& s) { lint::initialize(s); }
    static void process(State& s, opxy::Buffer b, const opxy::Transport&, i32* l, i32* r, const i32* w) { lint::process(s, b, l, r, w); }
    static void display(DisplayState& d, const opxy::draw::Input& in, Frame& f) { lint::display(d, in, f); }
    static u32 page_default(u32 i) { return lint::fxdata::page_default[i]; }
    static u32 shift_default(u32 k) { return lint::fxdata::shift_default[k]; }
    static u32 choices(u32 k) { return lint::fxdata::choices[k]; }
    static const char* label(u32 k, u32 c) { return lint::fxdata::labels[k][c < lint::fxdata::choices[k] ? c : 0]; }
    static const char* name_of(u32 c) { return lint::fxdata::names[c]; }
    static u32 preset_count() { return lint::fxdata::preset_count; }
    static u32 preset(u32 n, u32 k) { return lint::fxdata::presets[n].page[k]; }
    static const char* preset_name(u32 n) { return lint::fxdata::presets[n < lint::fxdata::preset_count ? n : 0].name; }
    static const Op1fCard* card() { return &op1f_card_lint; }
    static unsigned ask() { return 0; }
    static unsigned memory_ask() { return 2; }
    static const char* key() { return "lint_row"; }
    static const char* tag() { return "lint/lint.cpp"; }
    static const char* name() { return "lint"; }
};
typedef op1f_effect::Pack<LintFx> FxPack;
typedef op1f_effect::Page<LintFx> FxPage;
}  // namespace

static_assert(op1f_effect::Layout<LintFx>::bytes <= 172032, "the recipe's state_bytes holds the effect's memory");

extern "C" void lint_process(const Op1fEffectBlock* b) OP1F_NAMED("lint_process");
extern "C" void lint_process(const Op1fEffectBlock* b) { FxPack::process(b); }
extern "C" void lint_shown(unsigned where, unsigned how) OP1F_NAMED("lint_shown");
extern "C" void lint_shown(unsigned where, unsigned how) { FxPage::shown(where, how); }
extern "C" int lint_input(const Op1fInput* e) OP1F_NAMED("lint_input");
extern "C" int lint_input(const Op1fInput* e) { return FxPage::input(e); }
extern "C" void lint_changed(unsigned where, unsigned which, unsigned how) OP1F_NAMED("lint_changed");
extern "C" void lint_changed(unsigned where, unsigned which, unsigned how) { FxPage::changed(where, which, how); }
extern "C" void lint_frame(const Op1fFrame* now) OP1F_NAMED("lint_frame");
extern "C" void lint_frame(const Op1fFrame* now) { FxPage::run(now); }

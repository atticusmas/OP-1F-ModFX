// chroma/pack.cpp - Chroma, the OP-XY's ethereal stereo console, as an open-field effect for the OP-1 Field.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Max Mockett
//
// Chroma's own code (src/: fx.cpp, display.cpp and their headers, as released in ModFX v1.9.3) runs unchanged;
// common/effect_pack.h and effect_page.h are the OP-1 Field around it, and hand it the OP-1 Field's tempo and play state
// as the OP-XY's transport. This file gives them Chroma: its controls, and how its optical bench's greys become colours
// on the OP-1 Field: a dark indigo bench in cool steel, a brass lamp with an amber flame and beam, a glass-cyan prism,
// and its light leaving the prism in four spectral hues, so the fan reads as split light.

#include "effect_page.h"
#include "src/core.h"
#include "src/display.h"
#include "src/panel.h"
#include "art.h"
#include "fx_data.h"

// The OP-XY's adapter declares the effect's display function; here it is declared as display.cpp defines it.
namespace chroma { void display(DisplayState& state, const opxy::draw::Input& input, Frame& frame); }

extern "C" const Op1fCard op1f_card_chroma OP1F_NAMED("op1f_card_chroma");

namespace {
using op1f_effect::i32;
using op1f_effect::u32;
using field_screen::Controls;
using field_screen::mix;

struct Stop { unsigned char g; u32 rgb; };
template <int N>
u32 ramp(const Stop (&s)[N], u32 g) {
    if (g <= s[0].g) return s[0].rgb;
    for (int k = 1; k < N; ++k)
        if (g <= s[k].g) return mix(s[k - 1].rgb, s[k].rgb, static_cast<i32>((g - s[k - 1].g) * 256u / (s[k].g - s[k - 1].g)));
    return s[N - 1].rgb;
}
const Stop STEEL[] = {{0, 0x06070F}, {36, 0x10132A}, {90, 0x34406A}, {140, 0x6878A6}, {180, 0x98A8D2}, {235, 0xD6E0F6}, {255, 0xF2F6FF}};
const Stop BRASS[] = {{0, 0x0E0A06}, {90, 0x5A4220}, {140, 0x9A7438}, {180, 0xC9A15A}, {235, 0xF0D89A}, {255, 0xFFF0C8}};
const Stop FLAME[] = {{0, 0x1A0804}, {100, 0xA2380C}, {170, 0xFF8A2A}, {235, 0xFFD27A}, {255, 0xFFF4D0}};
const Stop GLASS[] = {{0, 0x04121A}, {90, 0x1E5A6E}, {170, 0x6CCCE0}, {235, 0xBFEFFF}, {255, 0xF0FCFF}};
const u32 RAY[4] = {0xC77DFF, 0x6EA8FE, 0xFFC46B, 0xFF6FA3};   // up near, up far, down near, down far
const u32 MOTE = 0xFFF0C0, HALO = 0x7FE0F0;

bool between(int n, int a, int b) { return n >= a && n <= b; }

struct Spec {
    static const unsigned art_items = chroma::art::item_count;
    static constexpr const chroma::art::Item* items = chroma::art::items;
    static constexpr const short* xy = chroma::art::xy;
    static const int q = chroma::art::q;
    static const unsigned char none = chroma::art::none;
    static const unsigned palette_count = chroma::art::palette_count;
    static constexpr const chroma::art::Shade* palette = chroma::art::palette;
    static const unsigned text_count = chroma::art::text_count;
    static constexpr const chroma::art::Slot* texts = chroma::art::texts;
    static const u32 background = 0x06070F;

    static bool skip(u32 node) { return node >= chroma::panel::kNodeBars && node < chroma::panel::kNodeBars + 8; }

    static u32 colour(int node, u32 item, u32 grey, bool stroke) {
        (void)item; (void)stroke;
        using namespace chroma::panel;
        if (between(node, 0, 3)) return mix(0x06070F, RAY[node], static_cast<i32>(64 + grey * 3 / 4));   // the light
        if (between(node, kNodeMotes, kNodeMotes + 7)) return mix(0x06070F, MOTE, static_cast<i32>(grey));
        if (between(node, kNodeHalos, kNodeHalos + 2)) return mix(0x06070F, HALO, static_cast<i32>(grey));
        if (node == kNodeBeamTop || node == kNodeBeamBottom || between(node, kGlyphFirst[0], kGlyphFirst[5] - 1))
            return ramp(FLAME, grey);
        if (between(node, kNodePrism, kNodePrismGlint) || node == kNodeGhost || between(node, kNodeInners, kNodeInners + 2) ||
            node == kNodeShutter || node == kNodeStraight)
            return ramp(GLASS, grey);
        if (node == kNodeCard) return ramp(BRASS, grey);
        if (node < 0) {
            // still artwork: the lamp's housing left of the card in brass, the rest of the bench in steel
            const auto& it = chroma::art::items[item];
            const short x0 = chroma::art::xy[2 * it.first];
            return x0 < 104 * chroma::art::q ? ramp(BRASS, grey) : ramp(STEEL, grey);
        }
        return ramp(STEEL, grey);
    }
    static u32 text_colour(u32 slot, u32 grey) { (void)slot; return ramp(STEEL, grey); }

    // Which controls move a node (display.cpp's notes): page 1 character, movement, diffuse, texture; page 2 tilt,
    // rate, time, drift; the shift row each module's effect.
    static Controls controls(u32 node) {
        using namespace chroma::panel;
        const int n = static_cast<int>(node);
        Controls c = {16, 16};
        if (n == kNodeBeamTop || n == kNodeBeamBottom || between(n, kGlyphFirst[0], kGlyphFirst[5] - 1)) { c.a = 0; c.b = 8; }
        else if (between(n, kNodePrism, kNodeGhost) || n == kNodeStopA || n == kNodeStopB || n == kNodeShutter ||
                 between(n, kNodeInners, kNodeInners + 2)) { c.a = 1; c.b = 9; }
        else if (between(n, 0, 3) || between(n, kNodeMotes, kNodeMotes + 7) || n == kNodeStraight) { c.a = 2; c.b = 7; }
        else if (between(n, kNodeLines, kNodeStatics + 18) || n == kNodeMaskA || n == kNodeMaskB) { c.a = 3; c.b = 11; }
        else if (n == kNodeCard) c.a = 4;
        else if (n == kNodeBob) c.a = 5;
        else if (between(n, kNodeScreen, kNodeScreen + kScreenParts - 1)) c.a = 6;
        else if (between(n, kNodeHalos, kNodeHalos + 2)) { c.a = 2; c.b = 10; }
        return c;
    }
};

struct ChromaFx {
    typedef chroma::State State;
    typedef chroma::DisplayState DisplayState;
    typedef chroma::Frame Frame;
    typedef ::Spec Spec;
    static const u32 buffer_words = chroma::kBufferWords;
    static void initialize(State& s) { chroma::initialize(s); }
    static void process(State& s, opxy::Buffer b, const opxy::Transport& t, i32* l, i32* r, const i32* w) { chroma::process(s, b, t, l, r, w); }
    static void display(DisplayState& d, const opxy::draw::Input& in, Frame& f) { chroma::display(d, in, f); }
    static u32 page_default(u32 i) { return chroma::fxdata::page_default[i]; }
    static u32 shift_default(u32 k) { return chroma::fxdata::shift_default[k]; }
    static u32 choices(u32 k) { return chroma::fxdata::choices[k]; }
    static const char* label(u32 k, u32 c) { return chroma::fxdata::labels[k][c < chroma::fxdata::choices[k] ? c : 0]; }
    static const char* name_of(u32 c) { return chroma::fxdata::names[c]; }
    static u32 preset_count() { return chroma::fxdata::preset_count; }
    static u32 preset(u32 n, u32 k) { return chroma::fxdata::presets[n].page[k]; }
    static const char* preset_name(u32 n) { return chroma::fxdata::presets[n < chroma::fxdata::preset_count ? n : 0].name; }
    static const Op1fCard* card() { return &op1f_card_chroma; }
    static unsigned ask() { return 0; }
    static unsigned memory_ask() { return 2; }
    static const char* key() { return "chroma_row"; }
    static const char* tag() { return "chroma/chroma.cpp"; }
    static const char* name() { return "chroma"; }
};
typedef op1f_effect::Pack<ChromaFx> FxPack;
typedef op1f_effect::Page<ChromaFx> FxPage;
}  // namespace

static_assert(op1f_effect::Layout<ChromaFx>::bytes <= 393216, "the recipe's state_bytes holds the effect's memory");

extern "C" void chroma_process(const Op1fEffectBlock* b) OP1F_NAMED("chroma_process");
extern "C" void chroma_process(const Op1fEffectBlock* b) { FxPack::process(b); }
extern "C" void chroma_shown(unsigned where, unsigned how) OP1F_NAMED("chroma_shown");
extern "C" void chroma_shown(unsigned where, unsigned how) { FxPage::shown(where, how); }
extern "C" int chroma_input(const Op1fInput* e) OP1F_NAMED("chroma_input");
extern "C" int chroma_input(const Op1fInput* e) { return FxPage::input(e); }
extern "C" void chroma_changed(unsigned where, unsigned which, unsigned how) OP1F_NAMED("chroma_changed");
extern "C" void chroma_changed(unsigned where, unsigned which, unsigned how) { FxPage::changed(where, which, how); }
extern "C" void chroma_frame(const Op1fFrame* now) OP1F_NAMED("chroma_frame");
extern "C" void chroma_frame(const Op1fFrame* now) { FxPage::run(now); }

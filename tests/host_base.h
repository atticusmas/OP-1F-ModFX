// host_base.h - the base's functions a pack calls, stood in for on Linux, for the tests (tests/run.sh, in Docker).
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Max Mockett
//
// One canvas of 480 x 224 RGB565 that the paint functions draw into, the four knob values of every place, which places
// ride the effect, and a working memory for the page. With HOST_FONT defined (tests/run.sh writes it from open-field's
// module/build_r6b_paint.cpp, the base's own font), op1f_paint_text draws as the base does; without it, it only measures.
#pragma once

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef HOST_FONT
#include HOST_FONT
#endif

namespace host {
const int W = 480, H = 224;
unsigned short canvas[W * H];
int values[32][4];
unsigned riding = 1u;
bool quiet_log = false;
}

extern "C" void op1f_log(int level, const char* file, int line, const char* format, ...) {
    if (host::quiet_log) return;
    std::va_list a;
    va_start(a, format);
    std::printf("log %d %s:%d: ", level, file, line);
    std::vprintf(format, a);
    std::printf("\n");
    va_end(a);
}
extern "C" void* op1f_memory(const Op1fCard*, unsigned) {
    static void* m = std::calloc(1, 917504);
    return m;
}
extern "C" int op1f_page_hold(const Op1fCard*, unsigned) { return 1; }
extern "C" int op1f_page_stand_in(const Op1fCard*, unsigned, void*) { return 1; }
extern "C" void op1f_paint_box(void* canvas, int x, int y, int w, int h, unsigned colour) {
    unsigned short* c = static_cast<unsigned short*>(canvas);
    for (int j = y < 0 ? 0 : y; j < y + h && j < host::H; ++j)
        for (int i = x < 0 ? 0 : x; i < x + w && i < host::W; ++i) c[j * host::W + i] = static_cast<unsigned short>(colour);
}
extern "C" void op1f_paint_block(void* canvas, int x, int y, int w, int h, const unsigned short* px, int stride, int key) {
    unsigned short* c = static_cast<unsigned short*>(canvas);
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            const int X = x + i, Y = y + j;
            if (X < 0 || Y < 0 || X >= host::W || Y >= host::H) continue;
            const unsigned short v = px[j * stride + i];
            if (key >= 0 && v == key) continue;
            c[Y * host::W + X] = v;
        }
}
extern "C" int op1f_paint_text(void* canvas, int x, int y, const char* text, unsigned colour, int scale) {
    if (!text || !text[0] || scale < 1 || scale > 8) return 0;
    int n = 0;
    while (text[n] && n < 128) ++n;
#ifdef HOST_FONT
    for (int k = 0; k < n; ++k) {
        unsigned code = static_cast<unsigned char>(text[k]);
        if (code < FIRST_GLYPH || code > LAST_GLYPH) code = '?';
        const unsigned char* g = FONT[code - FIRST_GLYPH];
        for (int row = 0; row < GLYPH_TALL; ++row)
            for (int bit = 0; bit < GLYPH_WIDE; ++bit)
                if (g[row] & (0x10u >> bit)) op1f_paint_box(canvas, x + (k * ADVANCE + bit) * scale, y + row * scale, scale, scale, colour);
    }
#else
    (void)canvas; (void)x; (void)y; (void)colour;
#endif
    return (6 * n - 1) * scale;
}
extern "C" int op1f_param_heard(const Op1fCard*, unsigned, unsigned place, unsigned index, int* out) {
    if (place >= 32 || index >= 4) return -1;
    *out = host::values[place][index];
    return 0;
}
extern "C" int op1f_param_set(const Op1fCard*, unsigned, unsigned place, unsigned index, int value) {
    if (place >= 32 || index >= 4) return -1;
    host::values[place][index] = value;
    return 0;
}
extern "C" unsigned op1f_riding(const Op1fCard*, unsigned) { return host::riding; }
extern "C" int op1f_value_get(const Op1fCard*, unsigned, unsigned, const char*, char*, unsigned) { return 0; }
extern "C" int op1f_value_set(const Op1fCard*, unsigned, unsigned, const char*, const char*) { return 0; }
// The stack switch (common/stack.s) on the unit; here the call runs on the test's own stack.
extern "C" void op1f_on_stack(void (*fn)(void*), void* arg, void*) { fn(arg); }

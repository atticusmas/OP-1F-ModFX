// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Open-XY contributors. Full licence text: LICENSE in this folder.
//
// Vendored unchanged below this header from open-xy (https://github.com/etcetc000/open-xy),
// sdk/include/opxy/transport.hpp at staging 9a6b1b8a.

#pragma once
#include <opxy/types.hpp>

namespace opxy {
// Advisory tempo and transport state, read by the SDK once per block.
// bpm_x10 == 0 means no valid tempo; ticks advance 96 per quarter note and
// only while playing.
struct Transport {
    u32 bpm_x10;
    u32 ticks96;
    bool playing;
};
}

// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Open-XY contributors. Full licence text: LICENSE in this folder.
//
// Vendored unchanged below this header from open-xy (https://github.com/etcetc000/open-xy),
// sdk/include/opxy/audio.hpp at staging 9a6b1b8a.

#pragma once
#include "types.hpp"

namespace opxy {
// The audio contract supplies aligned, non-null, non-overlapping buffers.
// Keep compiler aliasing annotations here, outside instrument source.
using Output = i32* __restrict;
using Parameters = const i32* __restrict;
using Pitch = const u32* __restrict;
const unsigned block_frames = 64;
}

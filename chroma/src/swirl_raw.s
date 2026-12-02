/* swirl_raw.s - Chroma's Swirl (the movement module), a 64-frame block: fx.cpp's swirl loop, bit for bit.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Max Mockett
 *
 * void chroma_swirl_raw(SwirlRaw* a)   (R0 = a)
 *
 * Each frame: the coefficient's ramp, both sides and the feedback into one chain, through 1 to 3 pairs of
 * first-order all-passes (each pair's input kept: the last two are blended at `part`), the feedback taken, and each
 * side's output. fx.cpp's arithmetic throughout.
 *
 * The struct (fx.cpp's SwirlRaw), by byte: 0 the left frames, 4 the right, 8 the all-passes' state (two words a
 * stage: its last input, its last output), 12 k, 16 k's step a frame, 20 the feedback's gain, 24 part, 28 fed,
 * 32 the pairs, 36 sub's foot. A constant's load rides beside a DSP operation where one stands free (one load a bundle).
 * A CSYNC follows the loop (open-field's advice).
 */
.section .text
.align 4
.global _chroma_swirl_raw
.type _chroma_swirl_raw, STT_FUNC
_chroma_swirl_raw:
	[--SP] = (R7:4, P5:3);
	P5 = R0;
	P3 = [P5 + 0];
	P4 = [P5 + 4];
	R7 = [P5 + 12];
	R6 = [P5 + 36];
	P0 = 64;
	LSETUP (.Lframe, .Lframe_end) LC0 = P0;
.Lframe:
	/* k += step; v = ((l / 2 + r / 2) + back x fed) / 2; each constant's load rides beside a DSP operation */
	R0 = [P5 + 16];
	R7 = R7 + R0 (NS) || R0 = [P3] || NOP;
	R1 = [P4];
	R0 = R0 >>> 1 || R3 = [P5 + 20] || NOP;
	R1 = R1 >>> 1 || R2 = [P5 + 28] || NOP;
	R1 = R0 + R1 (S);
	R3 = R3 * R2 (T) || P0 = [P5 + 8] || NOP;
	R2 = R1 + R3 (S) || P1 = [P5 + 32] || NOP;
	R2 >>>= 1;
	R4 = R2;
	R5 = R2;
	LSETUP (.Lpair, .Lpair_end) LC1 = P1;
.Lpair:
	R4 = R5;
	R5 = R2;
	/* y = k (v - y1) + x1, twice: the second stage's y1 is read before the first stage's two stores */
	R3 = [P0 + 4];
	R3 = R2 - R3 (S);
	R3 = MAX(R3, R6) || R0 = [P0] || NOP;
	R3 = R7 * R3 (T) || R1 = [P0 + 12] || NOP;
	R3 = R3 + R0 (S);
	[P0++] = R2;
	[P0++] = R3;
	R1 = R3 - R1 (S);
	R1 = MAX(R1, R6) || R0 = [P0] || NOP;
	R1 = R7 * R1 (T);
	R2 = R1 + R0 (S);
	[P0++] = R3;
.Lpair_end:
	[P0++] = R2;
	/* wet0 = blend(before, v, part), wet1 = blend(earlier, before, part) */
	R0 = R2 >>> 1 || R3 = [P5 + 24] || NOP;
	R1 = R5 >>> 1;
	R0 = R0 - R1 (NS);
	R0 = R3 * R0 (T);
	R2 = R5 + R0 (S);
	R2 = R2 + R0 (S);
	R1 = R5 >>> 1;
	R0 = R4 >>> 1;
	R1 = R1 - R0 (NS);
	R1 = R3 * R1 (T);
	R4 = R4 + R1 (S);
	R4 = R4 + R1 (S) || R0 = [P3] || NOP;
	/* fed = wet0 + wet0 */
	R1 = R2 + R2 (S);
	[P5 + 28] = R1;
	/* l = out0 + out0 / 4, out0 = l / 2 + wet0; the same on the right with wet1 */
	R0 >>>= 1;
	R0 = R0 + R2 (S);
	R1 = R0 >>> 2;
	R0 = R0 + R1 (S);
	[P3++] = R0;
	R0 = [P4];
	R0 >>>= 1;
	R0 = R0 + R4 (S);
	R1 = R0 >>> 2;
	R0 = R0 + R1 (S);
.Lframe_end:
	[P4++] = R0;
	[P5 + 12] = R7;
	CSYNC;
	(R7:4, P5:3) = [SP++];
	RTS;
.size _chroma_swirl_raw, .-_chroma_swirl_raw

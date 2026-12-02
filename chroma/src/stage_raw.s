/* stage_raw.s - Chroma's driven stage (Drive and Fuzz, the character module), one channel of a 64-frame block:
 * fx.cpp's stage loop, bit for bit.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Max Mockett
 *
 * void chroma_stage_raw(StageRaw* a)   (R0 = a)
 *
 * Each frame: the drive's gain (Gain::apply: saturated where x / 2^12 is past the gain's limit), the curve read
 * between two of its 129 points, the makeup gain, the darkening one-pole (loss), the centre held (about 20 Hz),
 * and the result blended into the frame at the wet level. fx.cpp's arithmetic throughout.
 *
 * The struct (fx.cpp's StageRaw), by byte: 0 the frames, 4 the curve, 8 and 12 the drive's q12 and limit, 16 and
 * 20 the makeup's, 24 loss, 28 wet, 32 the one-pole, 36 the last one-pole, 40 the held centre, 44 sub's foot,
 * 48 0x7fffffff, 52 0x80000000, 56 the centre's pole. A constant's load rides beside a DSP operation where one stands
 * free (one load a bundle, never into a register the operation writes). A CSYNC follows the loop (open-field's advice).
 */
.section .text
.align 4
.global _chroma_stage_raw
.type _chroma_stage_raw, STT_FUNC
_chroma_stage_raw:
	[--SP] = (R7:4, P5:3);
	P5 = R0;
	P3 = [P5 + 0];
	P2 = [P5 + 4];
	R7 = [P5 + 32];
	R6 = [P5 + 36];
	R5 = [P5 + 40];
	P0 = 64;
	LSETUP (.Lframe, .Lframe_end) LC0 = P0;
.Lframe:
	R0 = [P3];
	/* t = drive.apply(x); each constant's load rides beside a DSP operation */
	R2 = R0 >>> 12 || R1 = [P5 + 8] || NOP;
	R3 = 4095 (Z);
	R3 = R0 & R3;
	R3 *= R1;
	R3 = R3 >>> 12 || R4 = [P5 + 48] || NOP;
	R1 *= R2;
	R1 = R1 + R3 (S) || R3 = [P5 + 12] || NOP;
	CC = R3 < R2;
	IF CC R1 = R4;
	R3 = -R3 (S) || R4 = [P5 + 52] || NOP;
	CC = R2 < R3;
	IF CC R1 = R4;
	/* shaped(table, t) */
	BITTGL (R1, 31);
	R1 >>= 8;
	R2 = R1 >> 17;
	R3 = R1 >> 9;
	R3 = R3.B (Z);
	P1 = R2;
	P1 = P2 + (P1 << 2);
	R2 = [P1];
	R1 = R2 >>> 8 || R4 = [P1 + 4] || NOP;
	R4 >>>= 8;
	R4 = R4 - R1 (NS);
	R4 *= R3;
	R1 = R2 + R4 (NS) || R0 = [P5 + 48] || NOP;
	/* y = makeup.apply */
	R3 = R1 >>> 12 || R2 = [P5 + 16] || NOP;
	R4 = 4095 (Z);
	R4 = R1 & R4;
	R4 *= R2;
	R4 >>>= 12;
	R2 *= R3;
	R2 = R2 + R4 (S) || R4 = [P5 + 20] || NOP;
	CC = R4 < R3;
	IF CC R2 = R0;
	R4 = -R4 (S) || R0 = [P5 + 52] || NOP;
	CC = R3 < R4;
	IF CC R2 = R0;
	/* post = post + loss (y - post) */
	R1 = R2 - R7 (S) || R3 = [P5 + 44] || NOP;
	R1 = MAX(R1, R3) || R2 = [P5 + 24] || NOP;
	R1 = R2 * R1 (T) || R4 = [P5 + 56] || NOP;
	R7 = R7 + R1 (S);
	/* centred = (post - in) + held x 0.994 (about 20 Hz) */
	R1 = R7 - R6 (S);
	R1 = MAX(R1, R3);
	R2 = R5 * R4 (T);
	R1 = R1 + R2 (S) || R0 = [P3] || NOP;
	R6 = R7;
	R5 = R1;
	/* x = blend(x, centred, wet) */
	R2 = R1 >>> 1 || R3 = [P5 + 28] || NOP;
	R4 = R0 >>> 1;
	R2 = R2 - R4 (NS);
	R2 = R3 * R2 (T);
	R0 = R0 + R2 (S);
	R0 = R0 + R2 (S);
.Lframe_end:
	[P3++] = R0;
	[P5 + 32] = R7;
	[P5 + 36] = R6;
	[P5 + 40] = R5;
	CSYNC;
	(R7:4, P5:3) = [SP++];
	RTS;
.size _chroma_stage_raw, .-_chroma_stage_raw

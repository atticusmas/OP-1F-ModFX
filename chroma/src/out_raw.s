/* out_raw.s - Chroma's way out, one channel of a 64-frame block: process's output loop in fx.cpp, bit for bit.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Max Mockett
 *
 * void chroma_out_raw(OutRaw* a)   (R0 = a)
 *
 * Each frame: the soft limit (1.5u - 0.5u^3, then two thirds), held within half scale, shifted down by the lift.
 * The struct (fx.cpp's OutRaw), by byte: 0 the frames, 4 the lift, 8 two thirds, 12 half scale, 16 its negative.
 * fx.cpp's arithmetic: mul the truncating fractional multiply, add the saturating add. A CSYNC follows the loop
 * (open-field's advice).
 */
.section .text
.align 4
.global _chroma_out_raw
.type _chroma_out_raw, STT_FUNC
_chroma_out_raw:
	[--SP] = (R7:4, P5:3);
	P5 = R0;
	P3 = [P5 + 0];
	R7 = [P5 + 4];
	R6 = [P5 + 8];
	R5 = [P5 + 12];
	R4 = [P5 + 16];
	P0 = 64;
	LSETUP (.Lout, .Lout_end) LC0 = P0;
.Lout:
	R0 = [P3];
	/* soft(u) = (u + u / 2) - cube / 2, cube = u u u */
	R1 = R0 * R0 (T);
	R1 = R1 * R0 (T);
	R1 >>>= 1;
	R1 = -R1;
	R2 = R0 >>> 1;
	R2 = R0 + R2 (S);
	R2 = R2 + R1 (S);
	/* limit = soft x two thirds, held within half scale, then the lift taken off */
	R2 = R2 * R6 (T);
	R2 = MIN(R2, R5);
	R2 = MAX(R2, R4);
	R2 >>>= R7;
.Lout_end:
	[P3++] = R2;
	CSYNC;
	(R7:4, P5:3) = [SP++];
	RTS;
.size _chroma_out_raw, .-_chroma_out_raw

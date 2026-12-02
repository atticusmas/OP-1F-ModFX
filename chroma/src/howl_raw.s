/* howl_raw.s - Chroma's Howl (the character module), one channel of a 64-frame block: fx.cpp's howl loop, bit for
 * bit.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Max Mockett
 *
 * void chroma_howl_raw(HowlRaw* a)   (R0 = a)
 *
 * Each frame: the drive's gain (Gain::apply: saturated where x / 2^12 is past the gain's limit) and the gentle clip,
 * then the state-variable filter (low, damped, high, the band clipped gently), and the band and low together at the
 * level, blended into the frame at the wet level. fx.cpp's arithmetic throughout.
 *
 * The struct (fx.cpp's HowlRaw), by byte: 0 the frames, 4 and 8 the drive's q12 and limit, 12 f, 16 q, 20 the
 * level, 24 wet, 28 the band, 32 the low, 36 sub's foot, 40 0x7fffffff, 44 0x80000000. A constant's load rides beside a
 * DSP operation where one stands free (one load a bundle). A CSYNC follows the loop (open-field's advice).
 */
.section .text
.align 4
.global _chroma_howl_raw
.type _chroma_howl_raw, STT_FUNC
_chroma_howl_raw:
	[--SP] = (R7:4, P5:3);
	P5 = R0;
	P3 = [P5 + 0];
	R7 = [P5 + 28];
	R6 = [P5 + 32];
	R5 = [P5 + 12];
	P0 = 64;
	LSETUP (.Lframe, .Lframe_end) LC0 = P0;
.Lframe:
	R0 = [P3];
	/* t = drive.apply(x); each constant's load rides beside a DSP operation */
	R2 = R0 >>> 12 || R1 = [P5 + 4] || NOP;
	R3 = 4095 (Z);
	R3 = R0 & R3;
	R3 *= R1;
	R3 = R3 >>> 12 || R4 = [P5 + 40] || NOP;
	R1 *= R2;
	R1 = R1 + R3 (S) || R3 = [P5 + 8] || NOP;
	CC = R3 < R2;
	IF CC R1 = R4;
	R3 = -R3 (S) || R4 = [P5 + 44] || NOP;
	CC = R2 < R3;
	IF CC R1 = R4;
	/* in = gentle(t): t - (t x (t < 0 ? ~t : t)) / 2 */
	R4 = R1 >>> 31;
	R4 = R4 ^ R1;
	R4 = R1 * R4 (T);
	R4 >>>= 1;
	R1 = R1 - R4 (NS);
	/* low = low + f band; q (16) and sub's foot (36) come in beside it */
	R2 = R5 * R7 (T) || R3 = [P5 + 16] || NOP;
	R6 = R6 + R2 (S) || R4 = [P5 + 36] || NOP;
	/* high = (in / 2 - low) - (damped + damped), each a sub */
	R3 = R3 * R7 (T);
	R3 = R3 + R3 (S);
	R1 >>>= 1;
	R1 = R1 - R6 (S);
	R1 = MAX(R1, R4);
	R1 = R1 - R3 (S);
	R1 = MAX(R1, R4);
	/* band = gentle(band + f high) */
	R1 = R5 * R1 (T);
	R1 = R7 + R1 (S);
	R4 = R1 >>> 31;
	R4 = R4 ^ R1;
	R4 = R1 * R4 (T) || R2 = [P5 + 20] || NOP;
	R4 >>>= 1;
	R7 = R1 - R4 (NS);
	/* x = blend(x, (band + low) x level, wet) */
	R1 = R7 + R6 (S) || R3 = [P5 + 24] || NOP;
	R1 = R1 * R2 (T);
	R1 >>>= 1;
	R2 = R0 >>> 1;
	R1 = R1 - R2 (NS);
	R1 = R3 * R1 (T);
	R0 = R0 + R1 (S);
	R0 = R0 + R1 (S);
.Lframe_end:
	[P3++] = R0;
	[P5 + 28] = R7;
	[P5 + 32] = R6;
	CSYNC;
	(R7:4, P5:3) = [SP++];
	RTS;
.size _chroma_howl_raw, .-_chroma_howl_raw

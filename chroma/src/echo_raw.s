/* echo_raw.s - Chroma's Dusk and Tape (diffusion), one block of 64 frames, read raw: fx.cpp's echo_frames<Raw>,
 * bit for bit.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Max Mockett
 *
 * void chroma_echo_raw(EchoRaw* a)   (R0 = a)
 *
 * Each frame: both delays step on; left reads the line's high halves at the first, right the low halves at the
 * second, interpolated; each through its low-pass (dark) and the low-pass's own low-pass taken off (low cut); each
 * side's loop runs through the other, its feedback (a gain under one: one multiply), a soft limit and the grit's
 * mask, into one packed word at w; the two outputs are mixed in at the wet level against a quarter of the dry.
 * fx.cpp's arithmetic throughout (mul the truncating fractional multiply, add the saturating add, sub a saturating
 * subtract held at -1 + 2^-31, a tap (a x (256 - part) + b x part) x 256 in 16-bit samples).
 *
 * The struct (fx.cpp's EchoRaw), by byte: 0 the line, 4 l, 8 r, 12 w, 16 and 20 the delays, 24 and 28 their steps,
 * 32 and 36 the low-passes, 40 and 44 the low cuts, 48 dark, 52 low cut, 56 the feedback (q12 << 19), 60 the limit's
 * two thirds, 64 sub's foot, 68 the line's mask, 72 the grit, 76 the wet level, 80 and 84 scratch. The filters stay
 * in the struct; a CSYNC follows the loop, as open-field's advice on loops that store and load memory each frame asks.
 */
.section .text
.align 4
.global _chroma_echo_raw
.type _chroma_echo_raw, STT_FUNC
_chroma_echo_raw:
	[--SP] = (R7:4, P5:3);
	P5 = R0;
	P2 = [P5 + 0];
	P3 = [P5 + 4];
	P4 = [P5 + 8];
	R5 = [P5 + 12];
	R7 = [P5 + 68];
	P0 = 64;
	LSETUP (.Lframe, .Lframe_end) LC0 = P0;
.Lframe:
	/* the delays */
	R0 = [P5 + 16];
	R1 = [P5 + 24];
	R0 = R0 + R1 (NS);
	[P5 + 16] = R0;
	R2 = [P5 + 20];
	R1 = [P5 + 28];
	R2 = R2 + R1 (NS);
	[P5 + 20] = R2;
	/* y0: the high halves at the first delay */
	R1 = R0 >> 8;
	R1 = R5 - R1;
	R3 = R1 & R7;
	R1 += -1;
	R1 = R1 & R7;
	P0 = R3;
	P1 = R1;
	R4 = R0.B (Z);
	R1 = 256 (X);
	R1 = R1 - R4;
	P0 = P2 + (P0 << 2);
	P1 = P2 + (P1 << 2);
	R3 = W[P0 + 2] (X);
	R0 = W[P1 + 2] (X);
	A0 = R3.L * R1.L (IS);
	R6 = (A0 += R0.L * R4.L) (IS);
	R6 <<= 8;
	/* y1: the low halves at the second */
	R1 = R2 >> 8;
	R1 = R5 - R1;
	R3 = R1 & R7;
	R1 += -1;
	R1 = R1 & R7;
	P0 = R3;
	P1 = R1;
	R4 = R2.B (Z);
	R1 = 256 (X);
	R1 = R1 - R4;
	P0 = P2 + (P0 << 2);
	P1 = P2 + (P1 << 2);
	R3 = W[P0] (X);
	R0 = W[P1] (X);
	A0 = R3.L * R1.L (IS);
	R2 = (A0 += R0.L * R4.L) (IS);
	R2 <<= 8;
	/* low0 = low0 + dark (y0 - low0); low1 the same */
	R3 = [P5 + 64];
	R4 = [P5 + 48];
	R0 = [P5 + 32];
	R1 = R6 - R0 (S);
	R1 = MAX(R1, R3);
	R1 = R1 * R4 (T);
	R0 = R0 + R1 (S);
	[P5 + 32] = R0;
	R6 = [P5 + 36];
	R1 = R2 - R6 (S);
	R1 = MAX(R1, R3);
	R1 = R1 * R4 (T);
	R6 = R6 + R1 (S);
	[P5 + 36] = R6;
	/* high0 = high0 + cut (low0 - high0); out0 = low0 - high0; the same for 1 */
	R4 = [P5 + 52];
	R1 = [P5 + 40];
	R2 = R0 - R1 (S);
	R2 = MAX(R2, R3);
	R2 = R2 * R4 (T);
	R1 = R1 + R2 (S);
	[P5 + 40] = R1;
	R0 = R0 - R1 (S);
	R0 = MAX(R0, R3);
	R1 = [P5 + 44];
	R2 = R6 - R1 (S);
	R2 = MAX(R2, R3);
	R2 = R2 * R4 (T);
	R1 = R1 + R2 (S);
	[P5 + 44] = R1;
	R6 = R6 - R1 (S);
	R6 = MAX(R6, R3);
	[P5 + 80] = R0;
	/* in0 = l + feedback out1, limited, the grit's mask */
	R4 = [P5 + 56];
	R1 = R6 * R4 (T);
	R2 = [P3];
	R1 = R2 + R1 (S);
	R2 = R1 * R1 (T);
	R2 = R2 * R1 (T);
	R2 >>>= 1;
	R2 = -R2;
	R3 = R1 >>> 1;
	R1 = R1 + R3 (S);
	R1 = R1 + R2 (S);
	R3 = [P5 + 60];
	R1 = R1 * R3 (T);
	R2 = [P5 + 72];
	R1 = R1 & R2;
	[P5 + 84] = R1;
	/* in1 = r + feedback out0, the same */
	R1 = R0 * R4 (T);
	R2 = [P4];
	R1 = R2 + R1 (S);
	R2 = R1 * R1 (T);
	R2 = R2 * R1 (T);
	R2 >>>= 1;
	R2 = -R2;
	R4 = R1 >>> 1;
	R1 = R1 + R4 (S);
	R1 = R1 + R2 (S);
	R1 = R1 * R3 (T);
	R2 = [P5 + 72];
	R1 = R1 & R2;
	R2 = [P5 + 84];
	R2 = PACK(R2.H, R1.H);
	R1 = R5 & R7;
	P0 = R1;
	P0 = P2 + (P0 << 2);
	[P0] = R2;
	/* l = l + wet (out0 - l / 4); r the same */
	R3 = [P5 + 64];
	R4 = [P5 + 76];
	R0 = [P5 + 80];
	R1 = [P3];
	R2 = R1 >>> 2;
	R0 = R0 - R2 (S);
	R0 = MAX(R0, R3);
	R0 = R0 * R4 (T);
	R1 = R1 + R0 (S);
	[P3++] = R1;
	R1 = [P4];
	R2 = R1 >>> 2;
	R6 = R6 - R2 (S);
	R6 = MAX(R6, R3);
	R6 = R6 * R4 (T);
	R1 = R1 + R6 (S);
	[P4++] = R1;
.Lframe_end:
	R5 += 1;
	[P5 + 12] = R5;
	CSYNC;
	(R7:4, P5:3) = [SP++];
	RTS;
.size _chroma_echo_raw, .-_chroma_echo_raw

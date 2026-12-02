/* back_raw.s - Chroma's Back (diffusion), one block of 64 frames, read raw: fx.cpp's back_frames<Raw>, bit for bit.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Max Mockett
 *
 * void chroma_back_raw(BackRaw* a)   (R0 = a; the struct is fx.cpp's BackRaw, its offsets below)
 *
 * Each frame: the line is written from the last frame's two sums (their feedback, a soft limit, packed into one
 * word); then four heads, each a phase that wraps once a window and a delay that runs up from 2 frames across it,
 * read the line interpolated (left's heads 0 and 2 the high halves, right's 1 and 3 the low), weighed by a triangle
 * window; the two sums, lifted by a quarter, are mixed into the block at Amount. The arithmetic is fx.cpp's:
 * mul is the truncating fractional multiply, add the saturating add, sub a saturating subtract held at -1 + 2^-31,
 * a tap (a x (256 - part) + b x part) x 256 in 16-bit samples, the feedback x 0.3 one multiply by 1229 << 19.
 * The struct (fx.cpp's BackRaw), by byte: 0 the line, 4 l, 8 r, 12 w, 16 the phase's step, 20 the delay's run, 24 Amount,
 * 28 and 32 the last sums, 36 the four heads (phase, delay), 68 the feedback, 72 the limit's two thirds, 76 sub's foot,
 * 80 the line's mask. The heads' phases and delays stay in the struct (two loads and two stores a head a frame); a CSYNC follows the
 * loop, as open-field's advice on hand-written loops that store and load memory each frame asks.
 */

.section .text
.align 4
.global _chroma_back_raw
.type _chroma_back_raw, STT_FUNC
_chroma_back_raw:
	[--SP] = (R7:4, P5:3);
	[--SP] = FP;
	P5 = R0;
	P2 = [P5 + 0];
	P3 = [P5 + 4];
	P4 = [P5 + 8];
	R7 = [P5 + 80];
	P0 = 64;
	LSETUP (.Lframe, .Lframe_end) LC0 = P0;
.Lframe:
	/* ---- the write: limit(l + 0.3 last1) high, limit(r + 0.3 last0) high, at w & mask */
	R2 = [P5 + 68];
	R1 = [P5 + 32];
	R1 = R1 * R2 (T);
	R0 = [P3];
	R0 = R0 + R1 (S);
	R1 = R0 * R0 (T);
	R1 = R1 * R0 (T);
	R1 >>>= 1;
	R1 = -R1;
	R3 = R0 >>> 1;
	R0 = R0 + R3 (S);
	R0 = R0 + R1 (S);
	R3 = [P5 + 72];
	R0 = R0 * R3 (T);
	R1 = [P5 + 28];
	R1 = R1 * R2 (T);
	R4 = [P4];
	R4 = R4 + R1 (S);
	R1 = R4 * R4 (T);
	R1 = R1 * R4 (T);
	R1 >>>= 1;
	R1 = -R1;
	R2 = R4 >>> 1;
	R4 = R4 + R2 (S);
	R4 = R4 + R1 (S);
	R4 = R4 * R3 (T);
	R5 = [P5 + 12];
	R1 = R5 & R7;
	P0 = R1;
	R0 = PACK(R0.H, R4.H);
	P0 = P2 + (P0 << 2);
	[P0] = R0;

	/* ---- the heads. FP walks them: phase at [FP], delay at [FP + 4]. R6 the left's sum, then the right's. */
	FP = P5;
	FP += 36;
	R6 = 0;
	/* head 0 (left) */
	R0 = [FP];
	R1 = [P5 + 16];
	R2 = R0 + R1 (NS);
	CC = R2 < R0 (IU);
	R3 = [FP + 4];
	R1 = [P5 + 20];
	R3 = R3 + R1 (NS);
	R1 = 512 (X);
	IF CC R3 = R1;
	[FP] = R2;
	[FP + 4] = R3;
	R1 = R3 >> 8;
	R1 = R5 - R1;
	R4 = R1 & R7;
	R1 += -1;
	R1 = R1 & R7;
	P0 = R4;
	P1 = R1;
	R4 = R3.B (Z);
	R1 = 256 (X);
	R1 = R1 - R4;
	R0 = R2 >>> 31;
	R0 = R0 ^ R2;
	P0 = P2 + (P0 << 2);
	P1 = P2 + (P1 << 2);
	R2 = W[P0 + 2] (X);
	R3 = W[P1 + 2] (X);
	A0 = R2.L * R1.L (IS);
	R2 = (A0 += R3.L * R4.L) (IS);
	R2 <<= 8;
	R6 = R2 * R0 (T);
	/* head 2 (left) */
	R0 = [FP + 16];
	R1 = [P5 + 16];
	R2 = R0 + R1 (NS);
	CC = R2 < R0 (IU);
	R3 = [FP + 20];
	R1 = [P5 + 20];
	R3 = R3 + R1 (NS);
	R1 = 512 (X);
	IF CC R3 = R1;
	[FP + 16] = R2;
	[FP + 20] = R3;
	R1 = R3 >> 8;
	R1 = R5 - R1;
	R4 = R1 & R7;
	R1 += -1;
	R1 = R1 & R7;
	P0 = R4;
	P1 = R1;
	R4 = R3.B (Z);
	R1 = 256 (X);
	R1 = R1 - R4;
	R0 = R2 >>> 31;
	R0 = R0 ^ R2;
	P0 = P2 + (P0 << 2);
	P1 = P2 + (P1 << 2);
	R2 = W[P0 + 2] (X);
	R3 = W[P1 + 2] (X);
	A0 = R2.L * R1.L (IS);
	R2 = (A0 += R3.L * R4.L) (IS);
	R2 <<= 8;
	R2 = R2 * R0 (T);
	R6 = R6 + R2 (S);
	/* last0 = sum + sum / 4; l = l + Amount (last0 - l) */
	R0 = R6 >>> 2;
	R6 = R6 + R0 (S);
	[P5 + 28] = R6;
	R0 = [P3];
	R6 = R6 - R0 (S);
	R1 = [P5 + 76];
	R6 = MAX(R6, R1);
	R1 = [P5 + 24];
	R6 = R6 * R1 (T);
	R0 = R0 + R6 (S);
	[P3++] = R0;
	/* head 1 (right) */
	R0 = [FP + 8];
	R1 = [P5 + 16];
	R2 = R0 + R1 (NS);
	CC = R2 < R0 (IU);
	R3 = [FP + 12];
	R1 = [P5 + 20];
	R3 = R3 + R1 (NS);
	R1 = 512 (X);
	IF CC R3 = R1;
	[FP + 8] = R2;
	[FP + 12] = R3;
	R1 = R3 >> 8;
	R1 = R5 - R1;
	R4 = R1 & R7;
	R1 += -1;
	R1 = R1 & R7;
	P0 = R4;
	P1 = R1;
	R4 = R3.B (Z);
	R1 = 256 (X);
	R1 = R1 - R4;
	R0 = R2 >>> 31;
	R0 = R0 ^ R2;
	P0 = P2 + (P0 << 2);
	P1 = P2 + (P1 << 2);
	R2 = W[P0] (X);
	R3 = W[P1] (X);
	A0 = R2.L * R1.L (IS);
	R2 = (A0 += R3.L * R4.L) (IS);
	R2 <<= 8;
	R6 = R2 * R0 (T);
	/* head 3 (right) */
	R0 = [FP + 24];
	R1 = [P5 + 16];
	R2 = R0 + R1 (NS);
	CC = R2 < R0 (IU);
	R3 = [FP + 28];
	R1 = [P5 + 20];
	R3 = R3 + R1 (NS);
	R1 = 512 (X);
	IF CC R3 = R1;
	[FP + 24] = R2;
	[FP + 28] = R3;
	R1 = R3 >> 8;
	R1 = R5 - R1;
	R4 = R1 & R7;
	R1 += -1;
	R1 = R1 & R7;
	P0 = R4;
	P1 = R1;
	R4 = R3.B (Z);
	R1 = 256 (X);
	R1 = R1 - R4;
	R0 = R2 >>> 31;
	R0 = R0 ^ R2;
	P0 = P2 + (P0 << 2);
	P1 = P2 + (P1 << 2);
	R2 = W[P0] (X);
	R3 = W[P1] (X);
	A0 = R2.L * R1.L (IS);
	R2 = (A0 += R3.L * R4.L) (IS);
	R2 <<= 8;
	R2 = R2 * R0 (T);
	R6 = R6 + R2 (S);
	/* last1, r */
	R0 = R6 >>> 2;
	R6 = R6 + R0 (S);
	[P5 + 32] = R6;
	R0 = [P4];
	R6 = R6 - R0 (S);
	R1 = [P5 + 76];
	R6 = MAX(R6, R1);
	R1 = [P5 + 24];
	R6 = R6 * R1 (T);
	R0 = R0 + R6 (S);
	[P4++] = R0;
	R5 += 1;
.Lframe_end:
	[P5 + 12] = R5;
	CSYNC;
	FP = [SP++];
	(R7:4, P5:3) = [SP++];
	RTS;
.size _chroma_back_raw, .-_chroma_back_raw

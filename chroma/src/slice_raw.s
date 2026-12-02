/* slice_raw.s - Chroma's Slice (diffusion), frames of a block read raw: fx.cpp's slice_frames<Raw>, bit for bit,
 * up to the first frame where a head starts a new slice.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Max Mockett
 *
 * u32 chroma_slice_raw(SliceRaw* a)   (R0 = a; answers the frames it ran)
 *
 * Runs `count` frames, or stops before the first one in which either head's phase wraps: a new slice draws a random
 * number and a new pan, which fx.cpp does for that frame (slice_frames<Raw> over one frame) before calling again.
 * Each frame: each head's delay moves by its own change and the bend, held between 64 frames and the line's end;
 * each head reads both sides of its two frames at once, the halves summed, weighed by its triangle window; the
 * heads' voices are panned, doubled, fed back crossed into the line through a soft limit at twice and half, and
 * mixed into the block at the wet level against a quarter of the dry. fx.cpp's arithmetic throughout.
 *
 * The struct (fx.cpp's SliceRaw), by byte: 0 the line, 4 l, 8 r, 12 the two heads (fx.cpp's Head: phase, delay,
 * delta, left, right), 16 the line's write count, 20 the phase's step, 24 the bend, 28 the delay's top, 32 the
 * feedback (q12 << 19), 36 the limit's two thirds, 40 sub's foot, 44 the line's mask, 48 the wet level, 52 the
 * frames to run, 56 and 60 scratch. A CSYNC follows the loop (open-field's advice on loops that store and load
 * memory each frame).
 */
.section .text
.align 4
.global _chroma_slice_raw
.type _chroma_slice_raw, STT_FUNC
_chroma_slice_raw:
	[--SP] = (R7:4, P5:3);
	[--SP] = FP;
	P5 = R0;
	P2 = [P5 + 0];
	P3 = [P5 + 4];
	P4 = [P5 + 8];
	FP = [P5 + 12];
	P0 = [P5 + 16];
	R7 = [P5 + 44];
	R5 = [P0];
	R0 = 0;
	M0 = R0;
.Lframe:
	R0 = M0;
	R1 = [P5 + 52];
	CC = R0 < R1 (IU);
	if !CC jump .Ldone;
	/* a frame where a head wraps is fx.cpp's */
	R1 = [P5 + 20];
	R0 = [FP + 0];
	R2 = R0 + R1 (NS);
	CC = R2 < R0 (IU);
	if CC jump .Ldone;
	R0 = [FP + 20];
	R3 = R0 + R1 (NS);
	CC = R3 < R0 (IU);
	if CC jump .Ldone;
	[FP + 0] = R2;
	[FP + 20] = R3;

	/* head 0: its delay, its two frames, its voice */
	R0 = [FP + 4];
	R1 = [FP + 8];
	R0 = R0 + R1 (NS);
	R1 = [P5 + 24];
	R0 = R0 + R1 (NS);
	R1 = 16384 (X);
	R0 = MAX(R0, R1);
	R1 = [P5 + 28];
	R0 = MIN(R0, R1);
	[FP + 4] = R0;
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
	R3 = [P0];
	R2 = [P1];
	A1 = R3.H * R1.L, A0 = R3.L * R1.L (IS);
	R1 = (A1 += R2.H * R4.L), R0 = (A0 += R2.L * R4.L) (IS);
	R1 <<= 7;
	R0 <<= 7;
	R1 = R1 + R0 (S);
	R0 = [FP + 0];
	R2 = R0 >>> 31;
	R0 = R0 ^ R2;
	R6 = R1 * R0 (T);
	[P5 + 56] = R6;

	/* head 1 */
	R0 = [FP + 24];
	R1 = [FP + 28];
	R0 = R0 + R1 (NS);
	R1 = [P5 + 24];
	R0 = R0 + R1 (NS);
	R1 = 16384 (X);
	R0 = MAX(R0, R1);
	R1 = [P5 + 28];
	R0 = MIN(R0, R1);
	[FP + 24] = R0;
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
	R3 = [P0];
	R2 = [P1];
	A1 = R3.H * R1.L, A0 = R3.L * R1.L (IS);
	R1 = (A1 += R2.H * R4.L), R0 = (A0 += R2.L * R4.L) (IS);
	R1 <<= 7;
	R0 <<= 7;
	R1 = R1 + R0 (S);
	R0 = [FP + 20];
	R2 = R0 >>> 31;
	R0 = R0 ^ R2;
	R4 = R1 * R0 (T);

	/* out0 = 2 (v0 left0 + v1 left1), out1 = 2 (v0 right0 + v1 right1); R6 v0, R4 v1 */
	R0 = [FP + 12];
	R0 = R6 * R0 (T);
	R1 = [FP + 32];
	R1 = R4 * R1 (T);
	R0 = R0 + R1 (S);
	R0 = R0 + R0 (S);
	R1 = [FP + 16];
	R1 = R6 * R1 (T);
	R2 = [FP + 36];
	R2 = R4 * R2 (T);
	R6 = R1 + R2 (S);
	R6 = R6 + R6 (S);
	[P5 + 56] = R0;
	/* in0 = l + feedback out1, then limit(2 in0) / 2: R3 */
	R4 = [P5 + 32];
	R1 = R6 * R4 (T);
	R2 = [P3];
	R1 = R2 + R1 (S);
	R1 = R1 + R1 (S);
	R2 = R1 * R1 (T);
	R2 = R2 * R1 (T);
	R2 >>>= 1;
	R2 = -R2;
	R3 = R1 >>> 1;
	R1 = R1 + R3 (S);
	R1 = R1 + R2 (S);
	R3 = [P5 + 36];
	R1 = R1 * R3 (T);
	R1 >>>= 1;
	[P5 + 60] = R1;
	/* in1 = r + feedback out0, the same */
	R1 = R0 * R4 (T);
	R2 = [P4];
	R1 = R2 + R1 (S);
	R1 = R1 + R1 (S);
	R2 = R1 * R1 (T);
	R2 = R2 * R1 (T);
	R2 >>>= 1;
	R2 = -R2;
	R4 = R1 >>> 1;
	R1 = R1 + R4 (S);
	R1 = R1 + R2 (S);
	R1 = R1 * R3 (T);
	R1 >>>= 1;
	R2 = [P5 + 60];
	R2 = PACK(R2.H, R1.H);
	R1 = R5 & R7;
	P0 = R1;
	P0 = P2 + (P0 << 2);
	[P0] = R2;
	/* l = l + wet (out0 - l / 4); r the same */
	R3 = [P5 + 40];
	R4 = [P5 + 48];
	R0 = [P5 + 56];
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
	R5 += 1;
	R0 = M0;
	R0 += 1;
	M0 = R0;
	jump .Lframe;
.Ldone:
	P0 = [P5 + 16];
	[P0] = R5;
	CSYNC;
	R0 = M0;
	FP = [SP++];
	(R7:4, P5:3) = [SP++];
	RTS;
.size _chroma_slice_raw, .-_chroma_slice_raw

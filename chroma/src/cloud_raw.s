/* cloud_raw.s - Chroma's Cloud (diffusion), one block of 64 frames, read raw: fx.cpp's cloud_steps<Raw>, bit for bit.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Max Mockett
 *
 * void chroma_cloud_raw(CloudRaw* a)   (R0 = a)
 *
 * The tank at half rate: two frames a step, the first halfway between the last two steps' outputs, the second a
 * step of the tank. Each step: the two inputs' one-pole (damp) on the halves summed since the last step x 0.35,
 * two all-passes each side, then the figure of eight: each loop a swayed all-pass (interpolated, its read fixed for
 * the block), a line, the low-pass, the decay, an all-pass and a line, crossing to the other loop; each ear hears
 * three taps of both loops, x 1.5 at the wet level. fx.cpp's arithmetic throughout (mul the truncating fractional
 * multiply, add the saturating add, sub a saturating subtract held at -1 + 2^-31, blend by halves).
 *
 * Every ring access is at (at + offset) & 32767, `at` falling a step at a time; the offsets are fixed for the block
 * and worked out in fx.cpp (CloudRaw's off[], in the order they are used below).
 *
 * The struct (fx.cpp's CloudRaw), by byte: 0 the ring, 4 l, 8 r, 12 at, 16..143 the 32 offsets, 144 the input's
 * gain (0.35), 148 damp, 152 decay, 156..168 the all-passes' gains (0.75, 0.625, 0.7, 0.5), 172 the wet level, 176
 * the mix (Amount), 180 and 184 the first loop's read (256 - part, part), 188 and 192 the second's, 196 sub's foot,
 * 200 the ring's mask; then the state: 204 and 208 the inputs summed, 212 and 216 the inputs' one-poles, 220 and 224
 * the loops' ends, 228 and 232 their low-passes, 236 and 240 the last outputs, 244 and 248 the outputs now. The state
 * stays in the struct; a CSYNC follows the loop (open-field's advice on loops that store and load memory each frame).
 */
/* The four steps used below, written out where they are used (bfin-elf-as takes no macro arguments here):
 *   LD dst, off:   dst = ring[(at + off[]) & mask]  (R6, P0 used)
 *   ST src, off:   ring[(at + off[]) & mask] = src
 *   PASS w, r, g:  R0 = ring_pass: d = ring[r]; fed = R0 + g d; ring[w] = fed; R0 = sub(d, g fed)  (R1..R3)
 *   BLEND d, x, y, w, t: d = blend(x, y, w): half = mul(w, (y >>> 1) - (x >>> 1)); x + half + half
 */
.section .text
.align 4
.global _chroma_cloud_raw
.type _chroma_cloud_raw, STT_FUNC
_chroma_cloud_raw:
	[--SP] = (R7:4, P5:3);
	P5 = R0;
	P2 = [P5 + 0];
	P3 = [P5 + 4];
	P4 = [P5 + 8];
	R5 = [P5 + 12];
	R4 = [P5 + 196];
	R7 = [P5 + 200];
	P1 = 32;
	LSETUP (.Lstep, .Lstep_end) LC0 = P1;
.Lstep:
	/* the first frame: its halves summed in, and it takes the halfway output */
	R0 = [P3];
	R1 = R0 >>> 1;
	R2 = [P5 + 204];
	R2 = R2 + R1 (S);
	[P5 + 204] = R2;
	R2 = [P5 + 236];
	R2 >>>= 1;
	R1 = [P5 + 244];
	R1 >>>= 1;
	R2 = R2 + R1 (S);
	/* BLEND R1, R0, R2, 176, R3 */
	R3 = R2 >>> 1;
	R6 = R0 >>> 1;
	R3 = R3 - R6 (NS);
	R6 = [P5 + 176];
	R3 = R6 * R3 (T);
	R1 = R0 + R3 (S);
	R1 = R1 + R3 (S);
	[P3++] = R1;
	R0 = [P4];
	R1 = R0 >>> 1;
	R2 = [P5 + 208];
	R2 = R2 + R1 (S);
	[P5 + 208] = R2;
	R2 = [P5 + 240];
	R2 >>>= 1;
	R1 = [P5 + 248];
	R1 >>>= 1;
	R2 = R2 + R1 (S);
	/* BLEND R1, R0, R2, 176, R3 */
	R3 = R2 >>> 1;
	R6 = R0 >>> 1;
	R3 = R3 - R6 (NS);
	R6 = [P5 + 176];
	R3 = R6 * R3 (T);
	R1 = R0 + R3 (S);
	R1 = R1 + R3 (S);
	[P4++] = R1;
	/* the second frame's halves */
	R0 = [P3];
	R0 >>>= 1;
	R2 = [P5 + 204];
	R2 = R2 + R0 (S);
	R0 = [P4];
	R0 >>>= 1;
	R3 = [P5 + 208];
	R3 = R3 + R0 (S);
	R5 += -1;
	/* the inputs' one-poles: cin = cin + damp (pass x 0.35 - cin) */
	R0 = [P5 + 144];
	R2 = R2 * R0 (T);
	R3 = R3 * R0 (T);
	R0 = [P5 + 212];
	R2 = R2 - R0 (S);
	R2 = MAX(R2, R4);
	R1 = [P5 + 148];
	R2 = R1 * R2 (T);
	R0 = R0 + R2 (S);
	[P5 + 212] = R0;
	R0 = [P5 + 216];
	R3 = R3 - R0 (S);
	R3 = MAX(R3, R4);
	R3 = R1 * R3 (T);
	R0 = R0 + R3 (S);
	[P5 + 216] = R0;
	R0 = 0;
	[P5 + 204] = R0;
	[P5 + 208] = R0;
	/* left's input all-passes, then right's: x0 kept at 252, x1 in R0 */
	R0 = [P5 + 212];
	/* PASS 16, 20, 156 */
	R6 = [P5 + 20];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R1 = [P0];
	R2 = [P5 + 156];
	R3 = R2 * R1 (T);
	R3 = R0 + R3 (S);
	R6 = [P5 + 16];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	[P0] = R3;
	R3 = R2 * R3 (T);
	R0 = R1 - R3 (S);
	R0 = MAX(R0, R4);
	/* PASS 24, 28, 160 */
	R6 = [P5 + 28];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R1 = [P0];
	R2 = [P5 + 160];
	R3 = R2 * R1 (T);
	R3 = R0 + R3 (S);
	R6 = [P5 + 24];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	[P0] = R3;
	R3 = R2 * R3 (T);
	R0 = R1 - R3 (S);
	R0 = MAX(R0, R4);
	[P5 + 252] = R0;
	R0 = [P5 + 216];
	/* PASS 32, 36, 156 */
	R6 = [P5 + 36];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R1 = [P0];
	R2 = [P5 + 156];
	R3 = R2 * R1 (T);
	R3 = R0 + R3 (S);
	R6 = [P5 + 32];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	[P0] = R3;
	R3 = R2 * R3 (T);
	R0 = R1 - R3 (S);
	R0 = MAX(R0, R4);
	/* PASS 40, 44, 160 */
	R6 = [P5 + 44];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R1 = [P0];
	R2 = [P5 + 160];
	R3 = R2 * R1 (T);
	R3 = R0 + R3 (S);
	R6 = [P5 + 40];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	[P0] = R3;
	R3 = R2 * R3 (T);
	R0 = R1 - R3 (S);
	R0 = MAX(R0, R4);
	[P5 + 256] = R0;
	/* loop one: v = x0 + decay back1; the swayed all-pass */
	R0 = [P5 + 252];
	R1 = [P5 + 152];
	R2 = [P5 + 224];
	R2 = R1 * R2 (T);
	R0 = R0 + R2 (S);
	/* LD R1, 48 */
	R6 = [P5 + 48];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R1 = [P0];
	R1 >>>= 8;
	R2 = [P5 + 180];
	R1 *= R2;
	/* LD R2, 52 */
	R6 = [P5 + 52];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R2 = [P0];
	R2 >>>= 8;
	R3 = [P5 + 184];
	R2 *= R3;
	R1 = R1 + R2 (NS);
	R2 = [P5 + 164];
	R3 = R2 * R1 (T);
	R3 = R0 + R3 (S);
	/* ST R3, 56 */
	R6 = [P5 + 56];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	[P0] = R3;
	R3 = R2 * R3 (T);
	R0 = R1 - R3 (S);
	R0 = MAX(R0, R4);
	/* ST R0, 60 */
	R6 = [P5 + 60];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	[P0] = R0;
	/* LD R0, 64 */
	R6 = [P5 + 64];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R0 = [P0];
	/* its low-pass, decay, all-pass, line */
	R1 = [P5 + 228];
	R0 = R0 - R1 (S);
	R0 = MAX(R0, R4);
	R2 = [P5 + 148];
	R0 = R2 * R0 (T);
	R1 = R1 + R0 (S);
	[P5 + 228] = R1;
	R2 = [P5 + 152];
	R0 = R1 * R2 (T);
	/* PASS 68, 72, 168 */
	R6 = [P5 + 72];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R1 = [P0];
	R2 = [P5 + 168];
	R3 = R2 * R1 (T);
	R3 = R0 + R3 (S);
	R6 = [P5 + 68];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	[P0] = R3;
	R3 = R2 * R3 (T);
	R0 = R1 - R3 (S);
	R0 = MAX(R0, R4);
	/* ST R0, 76 */
	R6 = [P5 + 76];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	[P0] = R0;
	/* LD R0, 80 */
	R6 = [P5 + 80];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R0 = [P0];
	[P5 + 220] = R0;
	/* loop two: v = x1 + decay back0 */
	R1 = [P5 + 152];
	R0 = R1 * R0 (T);
	R2 = [P5 + 256];
	R0 = R2 + R0 (S);
	/* LD R1, 84 */
	R6 = [P5 + 84];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R1 = [P0];
	R1 >>>= 8;
	R2 = [P5 + 188];
	R1 *= R2;
	/* LD R2, 88 */
	R6 = [P5 + 88];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R2 = [P0];
	R2 >>>= 8;
	R3 = [P5 + 192];
	R2 *= R3;
	R1 = R1 + R2 (NS);
	R2 = [P5 + 164];
	R3 = R2 * R1 (T);
	R3 = R0 + R3 (S);
	/* ST R3, 92 */
	R6 = [P5 + 92];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	[P0] = R3;
	R3 = R2 * R3 (T);
	R0 = R1 - R3 (S);
	R0 = MAX(R0, R4);
	/* ST R0, 96 */
	R6 = [P5 + 96];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	[P0] = R0;
	/* LD R0, 100 */
	R6 = [P5 + 100];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R0 = [P0];
	R1 = [P5 + 232];
	R0 = R0 - R1 (S);
	R0 = MAX(R0, R4);
	R2 = [P5 + 148];
	R0 = R2 * R0 (T);
	R1 = R1 + R0 (S);
	[P5 + 232] = R1;
	R2 = [P5 + 152];
	R0 = R1 * R2 (T);
	/* PASS 104, 108, 168 */
	R6 = [P5 + 108];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R1 = [P0];
	R2 = [P5 + 168];
	R3 = R2 * R1 (T);
	R3 = R0 + R3 (S);
	R6 = [P5 + 104];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	[P0] = R3;
	R3 = R2 * R3 (T);
	R0 = R1 - R3 (S);
	R0 = MAX(R0, R4);
	/* ST R0, 112 */
	R6 = [P5 + 112];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	[P0] = R0;
	/* LD R0, 116 */
	R6 = [P5 + 116];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R0 = [P0];
	[P5 + 224] = R0;
	/* the taps: t0 = tap5h + (tap9q - tap11h), t1 = tap9h + (tap5q - tap7h) */
	/* LD R0, 124 */
	R6 = [P5 + 124];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R0 = [P0];
	/* LD R1, 128 */
	R6 = [P5 + 128];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R1 = [P0];
	R0 = R0 - R1 (S);
	R0 = MAX(R0, R4);
	/* LD R1, 120 */
	R6 = [P5 + 120];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R1 = [P0];
	R0 = R1 + R0 (S);
	/* LD R1, 136 */
	R6 = [P5 + 136];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R1 = [P0];
	/* LD R2, 140 */
	R6 = [P5 + 140];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R2 = [P0];
	R1 = R1 - R2 (S);
	R1 = MAX(R1, R4);
	/* LD R2, 132 */
	R6 = [P5 + 132];
	R6 = R6 + R5;
	R6 = R6 & R7;
	P0 = R6;
	P0 = P2 + (P0 << 2);
	R2 = [P0];
	R1 = R2 + R1 (S);
	/* last = now; now = 1.5 (t x wet) */
	R2 = [P5 + 244];
	[P5 + 236] = R2;
	R2 = [P5 + 248];
	[P5 + 240] = R2;
	R2 = [P5 + 172];
	R0 = R0 * R2 (T);
	R1 = R1 * R2 (T);
	R2 = R0 >>> 1;
	R0 = R0 + R2 (S);
	R2 = R1 >>> 1;
	R1 = R1 + R2 (S);
	[P5 + 244] = R0;
	[P5 + 248] = R1;
	/* the second frame takes the step's output */
	R2 = R0;
	R0 = [P3];
	/* BLEND R1, R0, R2, 176, R3 */
	R3 = R2 >>> 1;
	R6 = R0 >>> 1;
	R3 = R3 - R6 (NS);
	R6 = [P5 + 176];
	R3 = R6 * R3 (T);
	R1 = R0 + R3 (S);
	R1 = R1 + R3 (S);
	[P3++] = R1;
	R2 = [P5 + 248];
	R0 = [P4];
	/* BLEND R1, R0, R2, 176, R3 */
	R3 = R2 >>> 1;
	R6 = R0 >>> 1;
	R3 = R3 - R6 (NS);
	R6 = [P5 + 176];
	R3 = R6 * R3 (T);
	R1 = R0 + R3 (S);
	R1 = R1 + R3 (S);
.Lstep_end:
	[P4++] = R1;
	[P5 + 12] = R5;
	CSYNC;
	(R7:4, P5:3) = [SP++];
	RTS;
.size _chroma_cloud_raw, .-_chroma_cloud_raw

/* pitch_raw.s - Chroma's Pitch (movement), one block of 64 frames, read raw: fx.cpp's pitch_frames<Raw>, bit for bit.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Max Mockett
 *
 * void chroma_pitch_raw(PitchRaw* a)   (R0 = a)
 *
 * Each frame: the frame into the movement line; two overlapping grains a side, each a delay of its phase's top
 * bits plus 64 frames, read interpolated (16-bit samples) and weighed by its triangle window, the left's at the
 * phase and half a cycle on, the right's at a quarter and three quarters; each side rounded and coarsened (Drift),
 * then blended in at Amount. fx.cpp's arithmetic throughout.
 *
 * The struct (fx.cpp's PitchRaw), by byte: 0 the line, 4 l, 8 r, 12 w, 16 and 20 the phases, 24 and 28 their
 * steps, 32 the coarsening mask, 36 its rounding, 40 Amount, 44 the line's mask, 48 52 56 scratch. A CSYNC follows
 * the loop (open-field's advice).
 */
.section .text
.align 4
.global _chroma_pitch_raw
.type _chroma_pitch_raw, STT_FUNC
_chroma_pitch_raw:
	[--SP] = (R7:4, P5:3);
	P5 = R0;
	P2 = [P5 + 0];
	P3 = [P5 + 4];
	P4 = [P5 + 8];
	R5 = [P5 + 12];
	R7 = [P5 + 44];
	P0 = 64;
	LSETUP (.Lframe, .Lframe_end) LC0 = P0;
.Lframe:
	R0 = [P3];
	R1 = [P4];
	R0 = PACK(R0.H, R1.H);
	R1 = R5 & R7;
	P0 = R1;
	P0 = P2 + (P0 << 2);
	[P0] = R0;
	R0 = [P5 + 16];
	R1 = [P5 + 24];
	R0 = R0 + R1 (NS);
	[P5 + 16] = R0;
	R0 = [P5 + 20];
	R1 = [P5 + 28];
	R0 = R0 + R1 (NS);
	[P5 + 20] = R0;
	/* left: grains at p0 and p0 + 1/2 */
	R6 = [P5 + 16];
	[P5 + 48] = R6;
	R0 = R6 >> 13;
	R1 = 16384 (X);
	R0 = R0 + R1 (NS);
	R1 = R0 >> 8;
	R1 = R5 - R1;
	R2 = R1 & R7;
	R1 += -1;
	R1 = R1 & R7;
	P0 = R2;
	P1 = R1;
	R4 = R0.B (Z);
	R1 = 256 (X);
	R1 = R1 - R4;
	P0 = P2 + (P0 << 2);
	P1 = P2 + (P1 << 2);
	R2 = W[P0 + 2] (X);
	R3 = W[P1 + 2] (X);
	A0 = R2.L * R1.L (IS);
	R6 = (A0 += R3.L * R4.L) (IS);
	R6 <<= 8;
	R1 = [P5 + 48];
	R2 = R1 >>> 31;
	R1 = R1 ^ R2;
	R6 = R6 * R1 (T);
	[P5 + 52] = R6;
	R6 = [P5 + 16];
	R1.H = 0x8000;
	R1.L = 0;
	R6 = R6 + R1 (NS);
	[P5 + 48] = R6;
	R0 = R6 >> 13;
	R1 = 16384 (X);
	R0 = R0 + R1 (NS);
	R1 = R0 >> 8;
	R1 = R5 - R1;
	R2 = R1 & R7;
	R1 += -1;
	R1 = R1 & R7;
	P0 = R2;
	P1 = R1;
	R4 = R0.B (Z);
	R1 = 256 (X);
	R1 = R1 - R4;
	P0 = P2 + (P0 << 2);
	P1 = P2 + (P1 << 2);
	R2 = W[P0 + 2] (X);
	R3 = W[P1 + 2] (X);
	A0 = R2.L * R1.L (IS);
	R6 = (A0 += R3.L * R4.L) (IS);
	R6 <<= 8;
	R1 = [P5 + 48];
	R2 = R1 >>> 31;
	R1 = R1 ^ R2;
	R6 = R6 * R1 (T);
	R1 = [P5 + 52];
	R6 = R1 + R6 (NS);
	[P5 + 52] = R6;
	/* right: at p1 + 1/4 and p1 + 3/4 */
	R6 = [P5 + 20];
	R1.H = 0x4000;
	R1.L = 0;
	R6 = R6 + R1 (NS);
	[P5 + 48] = R6;
	R0 = R6 >> 13;
	R1 = 16384 (X);
	R0 = R0 + R1 (NS);
	R1 = R0 >> 8;
	R1 = R5 - R1;
	R2 = R1 & R7;
	R1 += -1;
	R1 = R1 & R7;
	P0 = R2;
	P1 = R1;
	R4 = R0.B (Z);
	R1 = 256 (X);
	R1 = R1 - R4;
	P0 = P2 + (P0 << 2);
	P1 = P2 + (P1 << 2);
	R2 = W[P0] (X);
	R3 = W[P1] (X);
	A0 = R2.L * R1.L (IS);
	R6 = (A0 += R3.L * R4.L) (IS);
	R6 <<= 8;
	R1 = [P5 + 48];
	R2 = R1 >>> 31;
	R1 = R1 ^ R2;
	R6 = R6 * R1 (T);
	[P5 + 56] = R6;
	R6 = [P5 + 20];
	R1.H = 0xc000;
	R1.L = 0;
	R6 = R6 + R1 (NS);
	[P5 + 48] = R6;
	R0 = R6 >> 13;
	R1 = 16384 (X);
	R0 = R0 + R1 (NS);
	R1 = R0 >> 8;
	R1 = R5 - R1;
	R2 = R1 & R7;
	R1 += -1;
	R1 = R1 & R7;
	P0 = R2;
	P1 = R1;
	R4 = R0.B (Z);
	R1 = 256 (X);
	R1 = R1 - R4;
	P0 = P2 + (P0 << 2);
	P1 = P2 + (P1 << 2);
	R2 = W[P0] (X);
	R3 = W[P1] (X);
	A0 = R2.L * R1.L (IS);
	R6 = (A0 += R3.L * R4.L) (IS);
	R6 <<= 8;
	R1 = [P5 + 48];
	R2 = R1 >>> 31;
	R1 = R1 ^ R2;
	R6 = R6 * R1 (T);
	R1 = [P5 + 56];
	R6 = R1 + R6 (NS);
	[P5 + 56] = R6;
	/* coarsened, then blended in at Amount */
	R0 = [P5 + 52];
	R1 = [P5 + 36];
	R0 = R0 + R1 (S);
	R1 = [P5 + 32];
	R0 = R0 & R1;
	R2 = [P3];
	R3 = R0 >>> 1;
	R4 = R2 >>> 1;
	R3 = R3 - R4 (NS);
	R4 = [P5 + 40];
	R3 = R4 * R3 (T);
	R2 = R2 + R3 (S);
	R2 = R2 + R3 (S);
	[P3++] = R2;
	R0 = [P5 + 56];
	R1 = [P5 + 36];
	R0 = R0 + R1 (S);
	R1 = [P5 + 32];
	R0 = R0 & R1;
	R2 = [P4];
	R3 = R0 >>> 1;
	R4 = R2 >>> 1;
	R3 = R3 - R4 (NS);
	R4 = [P5 + 40];
	R3 = R4 * R3 (T);
	R2 = R2 + R3 (S);
	R2 = R2 + R3 (S);
	[P4++] = R2;
.Lframe_end:
	R5 += 1;
	[P5 + 12] = R5;
	CSYNC;
	(R7:4, P5:3) = [SP++];
	RTS;
.size _chroma_pitch_raw, .-_chroma_pitch_raw

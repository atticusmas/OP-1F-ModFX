/* cass_raw.s - Chroma's Cass (texture), one block of 64 frames, read raw: fx.cpp's cass_frames<Raw>, bit for bit.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Max Mockett
 *
 * void chroma_cass_raw(CassRaw* a)   (R0 = a)
 *
 * Each frame: the frame into the texture line; left and right read back at their own wavering delays
 * (interpolated, 16-bit samples); each side's head bump (a one-pole at about 100 Hz, an eighth of it added), the
 * drive (Gain::apply), the gentle clip and the loss one-pole; the hiss from the shared generator, added to the left
 * and taken from the right; a dropout's frames lowered by 8. fx.cpp's arithmetic throughout.
 *
 * The struct (fx.cpp's CassRaw), by byte: 0 the line, 4 l, 8 r, 12 w, 16 and 20 the delays, 24 and 28 their steps,
 * 32 and 36 the bumps, 40 and 44 the losses, 48 the generator, 52 and 56 the dropouts' frames left, 60 and 64 the
 * drive's q12 and limit, 68 loss, 72 the hiss's shift, 76 sub's foot, 80 0x7fffffff, 84 0x80000000, 88 the line's
 * mask, 92 the bump's pole, 96 and 100 scratch. A CSYNC follows the loop (open-field's advice).
 */
.section .text
.align 4
.global _chroma_cass_raw
.type _chroma_cass_raw, STT_FUNC
_chroma_cass_raw:
	[--SP] = (R7:4, P5:3);
	P5 = R0;
	P2 = [P5 + 0];
	P3 = [P5 + 4];
	P4 = [P5 + 8];
	R5 = [P5 + 12];
	R7 = [P5 + 88];
	P0 = 64;
	LSETUP (.Lframe, .Lframe_end) LC0 = P0;
.Lframe:
	/* the line: this frame, packed */
	R0 = [P3];
	R1 = [P4];
	R0 = PACK(R0.H, R1.H);
	R1 = R5 & R7;
	P0 = R1;
	P0 = P2 + (P0 << 2);
	[P0] = R0;
	/* the two delays and their taps */
	R0 = [P5 + 16];
	R1 = [P5 + 24];
	R0 = R0 + R1 (NS);
	[P5 + 16] = R0;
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
	[P5 + 96] = R6;
	R0 = [P5 + 20];
	R1 = [P5 + 28];
	R0 = R0 + R1 (NS);
	[P5 + 20] = R0;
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
	[P5 + 100] = R6;
	/* left: head bump, drive, gentle clip, loss */
	R0 = [P5 + 96];
	R1 = [P5 + 32];
	R2 = R0 - R1 (S);
	R3 = [P5 + 76];
	R2 = MAX(R2, R3);
	R4 = [P5 + 92];
	R2 = R4 * R2 (T);
	R1 = R1 + R2 (S);
	[P5 + 32] = R1;
	R1 >>>= 3;
	R0 = R0 + R1 (S);
	R2 = R0 >>> 12;
	R3 = 4095 (Z);
	R3 = R0 & R3;
	R1 = [P5 + 60];
	R3 *= R1;
	R3 >>>= 12;
	R1 *= R2;
	R1 = R1 + R3 (S);
	R3 = [P5 + 64];
	CC = R3 < R2;
	R4 = [P5 + 80];
	IF CC R1 = R4;
	R3 = -R3;
	CC = R2 < R3;
	R4 = [P5 + 84];
	IF CC R1 = R4;
	/* gentle */
	R2 = R1 >>> 31;
	R2 = R2 ^ R1;
	R2 = R1 * R2 (T);
	R2 >>>= 1;
	R1 = R1 - R2 (NS);
	R2 = [P5 + 40];
	R3 = R1 - R2 (S);
	R4 = [P5 + 76];
	R3 = MAX(R3, R4);
	R4 = [P5 + 68];
	R3 = R4 * R3 (T);
	R2 = R2 + R3 (S);
	[P5 + 40] = R2;
	/* right */
	R0 = [P5 + 100];
	R1 = [P5 + 36];
	R2 = R0 - R1 (S);
	R3 = [P5 + 76];
	R2 = MAX(R2, R3);
	R4 = [P5 + 92];
	R2 = R4 * R2 (T);
	R1 = R1 + R2 (S);
	[P5 + 36] = R1;
	R1 >>>= 3;
	R0 = R0 + R1 (S);
	R2 = R0 >>> 12;
	R3 = 4095 (Z);
	R3 = R0 & R3;
	R1 = [P5 + 60];
	R3 *= R1;
	R3 >>>= 12;
	R1 *= R2;
	R1 = R1 + R3 (S);
	R3 = [P5 + 64];
	CC = R3 < R2;
	R4 = [P5 + 80];
	IF CC R1 = R4;
	R3 = -R3;
	CC = R2 < R3;
	R4 = [P5 + 84];
	IF CC R1 = R4;
	/* gentle */
	R2 = R1 >>> 31;
	R2 = R2 ^ R1;
	R2 = R1 * R2 (T);
	R2 >>>= 1;
	R1 = R1 - R2 (NS);
	R2 = [P5 + 44];
	R3 = R1 - R2 (S);
	R4 = [P5 + 76];
	R3 = MAX(R3, R4);
	R4 = [P5 + 68];
	R3 = R4 * R3 (T);
	R2 = R2 + R3 (S);
	[P5 + 44] = R2;
	/* hiss: the generator steps, its top bits */
	R0 = [P5 + 48];
	R1.H = 0x0019;
	R1.L = 0x660D;
	R0 *= R1;
	R1.H = 0x3C6E;
	R1.L = 0xF35F;
	R0 = R0 + R1 (NS);
	[P5 + 48] = R0;
	R1 = [P5 + 72];
	R0 >>>= R1;
	R2 = [P5 + 40];
	R2 = R2 + R0 (S);
	R3 = [P5 + 44];
	R3 = R3 - R0 (S);
	R4 = [P5 + 76];
	R3 = MAX(R3, R4);
	/* dropouts */
	R1 = [P5 + 52];
	CC = R1 == 0;
	if CC jump .Lkeep0;
	R1 += -1;
	[P5 + 52] = R1;
	R2 >>>= 3;
.Lkeep0:
	R1 = [P5 + 56];
	CC = R1 == 0;
	if CC jump .Lkeep1;
	R1 += -1;
	[P5 + 56] = R1;
	R3 >>>= 3;
.Lkeep1:
	[P3++] = R2;
	R5 += 1;
.Lframe_end:
	[P4++] = R3;
	[P5 + 12] = R5;
	CSYNC;
	(R7:4, P5:3) = [SP++];
	RTS;
.size _chroma_cass_raw, .-_chroma_cass_raw

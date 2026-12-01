/* stack.s - calls fn(arg) on a stack of the pack's own, then comes back to the caller's.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Max Mockett
 *
 * void op1f_on_stack(void (*fn)(void*), void* arg, void* top)
 *
 * Open Field runs an effect's process on the audio thread's small stack and asks that it use at most 1 KiB, its
 * callees included. Lint's process, as released for the OP-XY, takes about 1.1 KiB, and Chroma's about 1 KiB, so the
 * pack runs them on a stack in the effect's working memory instead (`top`: one past its highest word, 4-byte
 * aligned). The caller's stack keeps only this function's two words. R0 fn, R1 arg, R2 top; P0 and P1 are scratch
 * registers in the Blackfin ABI; the 12 bytes below the new stack pointer are the callee's argument area.
 */
.section .text
.align 2
.global op1f_on_stack
.type op1f_on_stack, STT_FUNC
op1f_on_stack:
	[--SP] = FP;
	[--SP] = RETS;
	P0 = R0;
	P1 = SP;
	SP = R2;
	[--SP] = P1;
	SP += -12;
	R0 = R1;
	CALL (P0);
	SP += 12;
	P1 = [SP++];
	SP = P1;
	RETS = [SP++];
	FP = [SP++];
	RTS;
.size op1f_on_stack, .-op1f_on_stack

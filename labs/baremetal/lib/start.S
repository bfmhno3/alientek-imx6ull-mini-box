/*
 * Reset code. The boot ROM may hand over with the MMU and caches enabled, so put
 * the CPU into a known state before touching memory. Like U-Boot, this assumes
 * that the ROM left no dirty lines in the D-cache and does not clean it.
 */
	.syntax unified
	.arm
	.section .text.start, "ax"
	.global _start
	.type _start, %function
_start:
	cpsid	aif, #0x13		@ SVC mode, interrupts masked

	@ ACTLR.SMP must be set before any cache or TLB maintenance operation
	@ (Cortex-A7 TRM).
	mrc	p15, 0, r0, c1, c0, 1
	orr	r0, r0, #(1 << 6)
	mcr	p15, 0, r0, c1, c0, 1
	isb

	mov	r0, #0
	mcr	p15, 0, r0, c8, c7, 0	@ invalidate the TLB
	mcr	p15, 0, r0, c7, c5, 0	@ invalidate the I-cache
	mcr	p15, 0, r0, c7, c5, 6	@ invalidate the branch predictor
	dsb
	isb

	mrc	p15, 0, r0, c1, c0, 0	@ SCTLR
	bic	r0, r0, #(1 << 0)	@ M: MMU
	bic	r0, r0, #(1 << 2)	@ C: D-cache
	bic	r0, r0, #(1 << 11)	@ Z: branch prediction
	bic	r0, r0, #(1 << 12)	@ I: I-cache
	bic	r0, r0, #(1 << 13)	@ V: vectors at VBAR, not 0xffff0000
	mcr	p15, 0, r0, c1, c0, 0
	isb

	ldr	sp, =__stack_top

	ldr	r0, =__bss_start
	ldr	r1, =__bss_end
	mov	r2, #0
1:	cmp	r0, r1
	strlo	r2, [r0], #4
	blo	1b

	bl	main
2:	wfe
	b	2b
	.size _start, . - _start

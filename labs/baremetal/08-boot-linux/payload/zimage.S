/*
 * A fake zImage: the header of a real one, code that reports the state it was
 * entered in, and 1.5 MiB of pattern that shows a short or misplaced read.
 */
	.syntax unified
	.arm
	.section .head, "ax"
	.global _start
_start:
	.rept	8
	nop
	.endr
	b	entry
	.word	0x016f2818		@ 0x24: zImage magic
	.word	__image_start		@ 0x28
	.word	__image_end		@ 0x2c

entry:
	@ Keep r0 to r2 as received and pass the CPU state on the stack.
	mrs	r3, cpsr
	mrc	p15, 0, r4, c1, c0, 0	@ SCTLR
	cpsid	aif, #0x13
	ldr	sp, =payload_stack_top
	push	{r4, r5}		@ fifth argument, sp stays aligned
	bl	payload_main
1:	wfe
	b	1b
	.ltorg

	.section .pattern, "a"
	.balign	4
	.global	pattern
pattern:
	.set	i, 0
	.rept	0x60000
	.word	(i * 0x9e3779b1) & 0xffffffff
	.set	i, i + 1
	.endr

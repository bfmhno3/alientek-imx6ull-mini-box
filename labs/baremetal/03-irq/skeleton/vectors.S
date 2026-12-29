/* Exception vectors. exceptions_init() points VBAR at this table. */
	.syntax unified
	.arm
	.section .text.vectors, "ax"
	.align	5			@ VBAR ignores the low 5 bits
	.global	vectors
vectors:
	b	.			@ reset
	@ TODO(lab): one branch for each of the other seven vectors
	b	.
	b	.
	b	.
	b	.
	b	.
	b	.
	b	.

	@ The handlers in exceptions.c take the faulting address in r0 and never
	@ return.
undefined_entry:
	mov	r0, lr			@ TODO(lab): correct the address
	bl	undefined_handler

prefetch_abort_entry:
	mov	r0, lr			@ TODO(lab): correct the address
	bl	prefetch_abort_handler

data_abort_entry:
	mov	r0, lr			@ TODO(lab): correct the address
	bl	data_abort_handler

irq_entry:
	@ TODO(lab): save what the C handler may clobber, call irq_dispatch and
	@ return to the interrupted instruction
	b	.

/* Exception vectors. exceptions_init() points VBAR at this table. */
	.syntax unified
	.arm
	.section .text.vectors, "ax"
	.align	5			@ VBAR ignores the low 5 bits
	.global	vectors
vectors:
	b	.			@ reset
	b	undefined_entry
	b	.			@ supervisor call
	b	prefetch_abort_entry
	b	data_abort_entry
	b	.			@ unused
	b	irq_entry
	b	.			@ FIQ

	@ LR holds the faulting address plus an offset that depends on the
	@ exception. These handlers never return.
undefined_entry:
	sub	r0, lr, #4
	bl	undefined_handler

prefetch_abort_entry:
	sub	r0, lr, #4
	bl	prefetch_abort_handler

data_abort_entry:
	sub	r0, lr, #8
	bl	data_abort_handler

	@ Runs on the IRQ stack with further IRQs masked, so no nesting. Six
	@ registers keep sp 8-byte aligned for the call.
irq_entry:
	sub	lr, lr, #4
	stmfd	sp!, {r0-r3, r12, lr}
	bl	irq_dispatch
	ldmfd	sp!, {r0-r3, r12, pc}^	@ ^ also restores CPSR

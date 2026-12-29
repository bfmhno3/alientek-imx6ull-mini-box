/*
 * Cache maintenance by set and way, following the example in the ARMv7-A
 * Architecture Reference Manual, and switching the MMU off.
 */
	.syntax unified
	.arm
	.text

	@ r0 = 0: invalidate, 1: clean and invalidate every data cache level.
	@ Clobbers r1-r10 and touches no memory, so it works while the D-cache
	@ is being switched off.
	.type	dcache_by_set_way, %function
dcache_by_set_way:
	dmb
	mrc	p15, 1, r1, c0, c0, 1	@ CLIDR
	ubfx	r2, r1, #24, #3		@ level of coherency
	mov	r3, #0			@ level
1:	cmp	r3, r2
	bhs	5f
	add	r4, r3, r3, lsl #1	@ CLIDR has 3 bits per level
	lsr	r4, r1, r4
	and	r4, r4, #7
	cmp	r4, #2			@ is there a data cache at this level?
	blo	4f
	lsl	r4, r3, #1
	mcr	p15, 2, r4, c0, c0, 0	@ CSSELR: select it
	isb
	mrc	p15, 1, r4, c0, c0, 0	@ CCSIDR: its geometry
	and	r5, r4, #7
	add	r5, r5, #4		@ set shift = log2(line size)
	ubfx	r6, r4, #3, #10		@ ways - 1
	ubfx	r7, r4, #13, #15	@ sets - 1
	clz	r8, r6			@ way shift
2:	mov	r9, r6			@ way
3:	lsl	r10, r9, r8
	orr	r10, r10, r7, lsl r5
	orr	r10, r10, r3, lsl #1
	cmp	r0, #0
	mcreq	p15, 0, r10, c7, c6, 2	@ DCISW
	mcrne	p15, 0, r10, c7, c14, 2	@ DCCISW
	subs	r9, r9, #1
	bge	3b
	subs	r7, r7, #1
	bge	2b
4:	add	r3, r3, #1
	b	1b
5:	mov	r3, #0
	mcr	p15, 2, r3, c0, c0, 0
	dsb
	isb
	bx	lr

	.global	dcache_inv_all
	.type	dcache_inv_all, %function
dcache_inv_all:
	push	{r4-r10, lr}
	mov	r0, #0
	bl	dcache_by_set_way
	pop	{r4-r10, pc}

	.global	dcache_clean_inv_all
	.type	dcache_clean_inv_all, %function
dcache_clean_inv_all:
	push	{r4-r10, lr}
	mov	r0, #1
	bl	dcache_by_set_way
	pop	{r4-r10, pc}

	@ In assembly because nothing may be stored between clearing SCTLR.C and
	@ the end of the clean: a dirty line would later overwrite it.
	.global	mmu_disable
	.type	mmu_disable, %function
mmu_disable:
	push	{r4-r10, lr}		@ cached; the clean writes it back
	mrc	p15, 0, r0, c1, c0, 0
	bic	r0, r0, #(1 << 2)	@ C: no new lines from here on
	mcr	p15, 0, r0, c1, c0, 0
	isb

	mov	r0, #1
	bl	dcache_by_set_way

	mrc	p15, 0, r0, c1, c0, 0
	bic	r0, r0, #(1 << 0)	@ M
	bic	r0, r0, #(1 << 12)	@ I
	mcr	p15, 0, r0, c1, c0, 0
	isb

	mov	r0, #0
	mcr	p15, 0, r0, c8, c7, 0	@ invalidate the TLB
	mcr	p15, 0, r0, c7, c5, 0	@ invalidate the I-cache
	mcr	p15, 0, r0, c7, c5, 6	@ invalidate the branch predictor
	dsb
	isb
	pop	{r4-r10, pc}

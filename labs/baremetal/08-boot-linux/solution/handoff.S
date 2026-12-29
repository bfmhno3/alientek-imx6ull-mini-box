/*
 * Enter the kernel. Documentation/arch/arm/booting.rst: r0 = 0, r1 = machine
 * type, r2 = device tree, SVC mode, IRQ and FIQ masked, MMU and D-cache off.
 */
	.syntax unified
	.arm
	.text
	.global	enter_kernel
	.type	enter_kernel, %function
	@ void enter_kernel(uint32_t zero, uint32_t machine, uint32_t dtb,
	@		    uint32_t entry)
enter_kernel:
	cpsid	aif, #0x13
	dsb
	isb
	bx	r3			@ r0 to r2 are already in place

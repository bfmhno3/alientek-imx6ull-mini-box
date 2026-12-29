/*
 * Enter the kernel: see Documentation/arch/arm/booting.rst.
 */
	.syntax unified
	.arm
	.text
	.global	enter_kernel
	.type	enter_kernel, %function
	@ void enter_kernel(uint32_t zero, uint32_t machine, uint32_t dtb,
	@		    uint32_t entry)
enter_kernel:
	@ TODO(lab): put the CPU into the required state and jump to the kernel
	b	.

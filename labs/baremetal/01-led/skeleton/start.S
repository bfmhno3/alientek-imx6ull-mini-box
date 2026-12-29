	.syntax unified
	.arm
	.section .text.start, "ax"
	.global _start
	.type _start, %function
_start:
	cpsid	aif, #0x13		@ SVC mode, interrupts masked

	@ TODO(lab): load __stack_top into sp

	@ TODO(lab): clear memory from __bss_start to __bss_end

	bl	main
2:	wfe
	b	2b
	.size _start, . - _start

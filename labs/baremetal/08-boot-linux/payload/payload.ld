OUTPUT_ARCH(arm)
ENTRY(_start)

SECTIONS
{
	. = 0x82000000;

	.image : {
		__image_start = .;
		*(.head)
		*(.text*)
		*(.rodata*)
		*(.data*)
		*(.pattern)
		__image_end = .;
	}

	.bss (NOLOAD) : ALIGN(8) {
		*(.bss*)
		. += 4K;
		payload_stack_top = .;
	}
}

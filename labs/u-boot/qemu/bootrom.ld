OUTPUT_ARCH(arm)
ENTRY(_start)
SECTIONS
{
	/* The top of DDR: out of the way of the images that the ROM loads. */
	. = 0x9ff00000;
	.text : { *(.text.start) *(.text*) *(.rodata*) }
	.data : ALIGN(4) { *(.data*) }
	.bss (NOLOAD) : ALIGN(4) {
		__bss_start = .;
		*(.bss*)
		. = ALIGN(4);
		__bss_end = .;
		. += 16K;
		__stack_top = ALIGN(8);
	}
}

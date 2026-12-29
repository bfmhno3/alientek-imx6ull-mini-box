OUTPUT_ARCH(arm)
ENTRY(_start)

MEMORY
{
	/* The boot ROM header occupies 0x00907000-0x00907fff. */
	OCRAM (rwx) : ORIGIN = 0x00908000, LENGTH = 64K
}

SECTIONS
{
	.text : {
		*(.text.start)
		*(.text*)
		*(.rodata*)
	} > OCRAM

	.data : ALIGN(4) {
		*(.data*)
	} > OCRAM

	.bss (NOLOAD) : ALIGN(4) {
		__bss_start = .;
		*(.bss*)
		. = ALIGN(4);
		__bss_end = .;
	} > OCRAM

	__stack_top = ORIGIN(OCRAM) + LENGTH(OCRAM);
}

ASSERT(__bss_end + 4K <= __stack_top, "no room for the stack")

#include "memtest.h"

uint32_t memtest_data_bus(volatile uint32_t *addr)
{
	uint32_t bad = 0;

	for (uint32_t pattern = 1; pattern; pattern <<= 1) {
		addr[0] = pattern;
		/* Drive the bus with something else, so it cannot echo. */
		addr[1] = ~pattern;
		bad |= addr[0] ^ pattern;
	}

	return bad;
}

/* A different value for every offset */
static uint32_t marker(uintptr_t offset)
{
	return 0xa5a50000u ^ offset;
}

uintptr_t memtest_addr_bus(uintptr_t base, size_t size)
{
	volatile uint32_t *first = (volatile uint32_t *)base;

	/*
	 * Offsets with a single bit set differ from each other in one or two
	 * address lines. The base is written last, so that an alias of the base
	 * shows up at a non-zero offset.
	 */
	for (uintptr_t off = 4; off < size; off <<= 1)
		*(volatile uint32_t *)(base + off) = marker(off);
	*first = marker(0);

	for (uintptr_t off = 4; off < size; off <<= 1)
		if (*(volatile uint32_t *)(base + off) != marker(off))
			return off;

	return 0;
}

/* Write addr ^ invert to every word, then read everything back. */
static uintptr_t fill_and_verify(uintptr_t base, size_t size, uint32_t invert)
{
	volatile uint32_t *p = (volatile uint32_t *)base;
	size_t words = size / sizeof(*p);

	for (size_t i = 0; i < words; i++)
		p[i] = (uintptr_t)&p[i] ^ invert;

	for (size_t i = 0; i < words; i++)
		if (p[i] != ((uintptr_t)&p[i] ^ invert))
			return (uintptr_t)&p[i];

	return 0;
}

uintptr_t memtest_range(uintptr_t base, size_t size)
{
	uintptr_t bad = fill_and_verify(base, size, 0);

	/* The inverse pass makes every bit hold both 0 and 1. */
	return bad ? bad : fill_and_verify(base, size, 0xffffffff);
}

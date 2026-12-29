#include "memtest.h"

uint32_t memtest_data_bus(volatile uint32_t *addr)
{
	/* TODO(lab): check every data line, using as few words as you can */
	(void)addr;
	return 0;
}

uintptr_t memtest_addr_bus(uintptr_t base, size_t size)
{
	/* TODO(lab): check every address line without testing every word */
	(void)base;
	(void)size;
	return 0;
}

uintptr_t memtest_range(uintptr_t base, size_t size)
{
	/* TODO(lab): make every bit of every word hold both 0 and 1 */
	(void)base;
	(void)size;
	return 0;
}

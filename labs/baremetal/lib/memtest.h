/* Memory tests. All of them overwrite the memory they test. */
#ifndef MEMTEST_H
#define MEMTEST_H

#include <stddef.h>
#include <stdint.h>

/* Walk a 1 through one word. Returns the bad data bits, 0 if none. */
uint32_t memtest_data_bus(volatile uint32_t *addr);
/*
 * Look for stuck or shorted address lines. size is a power of 2. Returns the
 * first bad offset from base, 0 if none.
 */
uintptr_t memtest_addr_bus(uintptr_t base, size_t size);
/* Test every word. Returns the first bad address, 0 if none. */
uintptr_t memtest_range(uintptr_t base, size_t size);

#endif

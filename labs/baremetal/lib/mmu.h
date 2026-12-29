/* Flat 1 MiB section mapping and cache control for the Cortex-A7. */
#ifndef MMU_H
#define MMU_H

#include <stdint.h>

extern uint32_t mmu_table[4096];

/* Build the table and turn on the MMU and caches. */
void mmu_init(void);
/* Clean the D-cache and turn the MMU and caches off. */
void mmu_disable(void);

void dcache_clean_inv_all(void);
/* Discards dirty lines: only for a cache whose contents are unknown. */
void dcache_inv_all(void);
void icache_enable(void);

#endif

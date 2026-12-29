/* ARMv7-A short-descriptor format with sections only (ARM ARM, chapter B3). */
#include "mmu.h"
#include "io.h"

/* TODO(lab): define the two section descriptors you need */

#define SCTLR_M (1u << 0)
#define SCTLR_C (1u << 2)
#define SCTLR_Z (1u << 11)
#define SCTLR_I (1u << 12)
#define SCTLR_TRE (1u << 28)
#define SCTLR_AFE (1u << 29)

uint32_t mmu_table[4096] __attribute__((aligned(16384)));

static uint32_t read_sctlr(void)
{
	uint32_t sctlr;

	__asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
	return sctlr;
}

static void write_sctlr(uint32_t sctlr)
{
	__asm__ volatile("mcr p15, 0, %0, c1, c0, 0" : : "r"(sctlr) : "memory");
	isb();
}

static void icache_invalidate(void)
{
	__asm__ volatile("mcr p15, 0, %0, c7, c5, 0" : : "r"(0)); /* ICIALLU */
	__asm__ volatile("mcr p15, 0, %0, c7, c5, 6" : : "r"(0)); /* BPIALL */
	dsb();
	isb();
}

void icache_enable(void)
{
	icache_invalidate();
	write_sctlr(read_sctlr() | SCTLR_I | SCTLR_Z);
}

void mmu_init(void)
{
	/* TODO(lab): build an identity map; leave unused megabytes invalid */

	/*
	 * TODO(lab): invalidate caches and TLB, set TTBR0, TTBCR and DACR, then
	 * turn on the MMU and caches. icache_invalidate(), read_sctlr() and
	 * write_sctlr() above help.
	 */
	(void)icache_invalidate;
}

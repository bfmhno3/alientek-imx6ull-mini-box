/* ARMv7-A short-descriptor format with sections only (ARM ARM, chapter B3). */
#include "mmu.h"
#include "io.h"

/* Bits of a section descriptor */
#define SECTION (2u << 0)
#define B (1u << 2)
#define C (1u << 3)
#define XN (1u << 4)
#define AP_RW (3u << 10)
#define TEX(x) ((uint32_t)(x) << 12)

/* Normal memory, write-back, write-allocate */
#define SECTION_NORMAL (SECTION | AP_RW | TEX(1) | C | B)
/* Device memory, never executed */
#define SECTION_DEVICE (SECTION | AP_RW | B | XN)

#define SCTLR_M (1u << 0)
#define SCTLR_C (1u << 2)
#define SCTLR_Z (1u << 11)
#define SCTLR_I (1u << 12)
#define SCTLR_TRE (1u << 28)
#define SCTLR_AFE (1u << 29)

uint32_t mmu_table[4096] __attribute__((aligned(16384)));

/* Identity-map the megabytes from first to last. */
static void map(uint32_t first, uint32_t last, uint32_t attributes)
{
	for (uint32_t mb = first; mb <= last; mb++)
		mmu_table[mb] = (mb << 20) | attributes;
}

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
	/* Everything not listed faults, so a null pointer is caught. */
	for (uint32_t mb = 0; mb < 4096; mb++)
		mmu_table[mb] = 0;
	map(0x009, 0x009, SECTION_NORMAL); /* OCRAM */
	map(0x00A, 0x00A, SECTION_DEVICE); /* GIC */
	map(0x020, 0x022, SECTION_DEVICE); /* peripherals */
	map(0x800, 0x9FF, SECTION_NORMAL); /* 512 MiB of DDR */

	/* start.S has set ACTLR.SMP, which all of this depends on. */
	dcache_inv_all();
	icache_invalidate();
	__asm__ volatile("mcr p15, 0, %0, c8, c7, 0" : : "r"(0)); /* TLBIALL */

	__asm__ volatile("mcr p15, 0, %0, c2, c0, 0"
			 :
			 : "r"(mmu_table));			  /* TTBR0 */
	__asm__ volatile("mcr p15, 0, %0, c2, c0, 2" : : "r"(0)); /* TTBCR */
	/* Domain 0 as client: the access bits are checked. */
	__asm__ volatile("mcr p15, 0, %0, c3, c0, 0" : : "r"(1)); /* DACR */
	dsb();
	isb();

	/* TRE and AFE would change what the descriptor bits mean. */
	write_sctlr((read_sctlr() & ~(SCTLR_TRE | SCTLR_AFE)) | SCTLR_M |
		    SCTLR_C | SCTLR_Z | SCTLR_I);
}

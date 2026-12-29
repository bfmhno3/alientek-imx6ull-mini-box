/*
 * Check the memory tests against faults that the MMU simulates, so they can be
 * seen to fail without a broken board. Part of the check, not of the exercise.
 */
#include <stdbool.h>
#include <stdint.h>

#include "clock.h"
#include "io.h"
#include "memtest.h"
#include "printf.h"
#include "uart.h"

#define HEALTHY 0x80000000u
#define ALIASED 0xC0000000u
/* The CAAM ROM: QEMU ignores writes and reads 0, like a dead data bus. */
#define DEAD 0x00100000u
#define SIZE (4u << 20)

/* A 1 MiB section, strongly ordered, read/write */
#define SECTION 0xC02u

static uint32_t table[4096] __attribute__((aligned(16384)));

/*
 * Identity mapping, except that 4 MiB at ALIASED all reach the same physical
 * megabyte, as if address lines 20 and 21 were not connected.
 */
static void mmu_on(void)
{
	uint32_t sctlr;

	for (uint32_t i = 0; i < 4096; i++)
		table[i] = (i << 20) | SECTION;
	for (uint32_t i = 0; i < SIZE >> 20; i++)
		table[(ALIASED >> 20) + i] = HEALTHY | SECTION;
	dsb();

	__asm__ volatile("mcr p15, 0, %0, c2, c0, 0"
			 :
			 : "r"(table));				  /* TTBR0 */
	__asm__ volatile("mcr p15, 0, %0, c2, c0, 2" : : "r"(0)); /* TTBCR */
	__asm__ volatile("mcr p15, 0, %0, c3, c0, 0" : : "r"(1)); /* DACR */
	__asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
	__asm__ volatile("mcr p15, 0, %0, c1, c0, 0" : : "r"(sctlr | 1));
	isb();
}

static void verdict(const char *name, bool right)
{
	printf("%s: %s\n", name, right ? "ok" : "wrong");
}

int main(void)
{
	clock_init();
	uart_init();
	mmu_on();

	verdict("healthy",
		memtest_data_bus((volatile uint32_t *)HEALTHY) == 0 &&
		    memtest_addr_bus(HEALTHY, SIZE) == 0 &&
		    memtest_range(HEALTHY, SIZE) == 0);
	verdict("stuck data",
		memtest_data_bus((volatile uint32_t *)DEAD) == 0xffffffff);
	verdict("aliased address", memtest_addr_bus(ALIASED, SIZE) != 0);
	verdict("aliased range", memtest_range(ALIASED, SIZE) != 0);
	return 0;
}

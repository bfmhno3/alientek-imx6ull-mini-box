#include <stdint.h>
#include <string.h>

#include "clock.h"
#include "irq.h"
#include "mmu.h"
#include "printf.h"
#include "timer.h"
#include "uart.h"

#define SRC ((uint32_t *)0x81000000)
#define DST ((uint32_t *)0x82000000)
#define COPY_BYTES (1u << 20)
#define COPY_WORDS (COPY_BYTES / 4)

static volatile uint32_t sink;

/* Registers only: measures instruction fetch and execution. */
static void compute(void)
{
	uint32_t x = 1;

	for (uint32_t i = 0; i < 4000000; i++)
		x = x * 1664525 + 1013904223;
	sink = x;
}

static void measure(const char *state)
{
	uint32_t start, copy;

	start = time_us();
	for (int i = 0; i < 4; i++)
		memcpy(DST, SRC, COPY_BYTES);
	copy = time_us() - start;

	start = time_us();
	compute();
	printf("%s copy %lu us, loop %lu us\n", state, copy, time_us() - start);
}

/* Data written through the cache must reach DDR when the MMU goes off. */
static void check_disable(void)
{
	uint32_t i;

	for (i = 0; i < COPY_WORDS; i++)
		DST[i] = ~i;
	mmu_disable();
	for (i = 0; i < COPY_WORDS && DST[i] == ~i; i++)
		;
	printf("data after mmu_disable %s\n", i == COPY_WORDS ? "ok" : "bad");
	mmu_init();
}

static void read_null(void)
{
	uint32_t value;

	/* In assembly: GCC turns a C null dereference into a trap. */
	__asm__ volatile("ldr %0, [%1]" : "=r"(value) : "r"(0));
	printf("read 0x%08lx from address 0\n", value);
}

int main(void)
{
	uint32_t sctlr;

	clock_init();
	uart_init();
	exceptions_init();
	timer_init();

	for (uint32_t i = 0; i < COPY_WORDS; i++)
		SRC[i] = i;

	measure("off");
	icache_enable();
	measure("icache");
	mmu_init();
	measure("all");
	check_disable();

	__asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
	printf("sctlr 0x%08lx\n", sctlr);
	printf("ready\n");

	for (;;)
		if (uart_getc() == 'n')
			read_null();
}

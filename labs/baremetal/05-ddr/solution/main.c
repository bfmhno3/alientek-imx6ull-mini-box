#include <stdint.h>

#include "clock.h"
#include "io.h"
#include "irq.h"
#include "memtest.h"
#include "mmdc.h"
#include "printf.h"
#include "timer.h"
#include "uart.h"

#define MDCTL REG32(0x021B0000)
#define MDASP REG32(0x021B0040)
#define MPDGCTRL0 REG32(0x021B083C)
#define MPRDDLCTL REG32(0x021B0848)
#define MPWRDLCTL REG32(0x021B0850)

#define DDR_BASE 0x80000000u
#define DDR_SIZE (512u << 20)
#define EDGE (16u << 20)
#define CHUNK (64u << 20)

/* In the format of ddr.cfg, ready to be copied back */
static void print_cal(const struct mmdc_cal *cal)
{
	printf("DATA 4 0x021B083C 0x%08lx\n", cal->gating);
	printf("DATA 4 0x021B0848 0x%08lx\n", cal->read);
	printf("DATA 4 0x021B0850 0x%08lx\n", cal->write);
}

static void calibrate(void)
{
	struct mmdc_cal cal = {MPDGCTRL0, MPRDDLCTL, MPWRDLCTL};
	uint32_t errors;

	printf("calibration before:\n");
	print_cal(&cal);
	errors = mmdc_calibrate(&cal);
	if (errors)
		printf("calibration failed, errors 0x%lx\n", errors);
	printf("calibration after:\n");
	print_cal(&cal);
}

static void report_range(const char *name, uintptr_t base, size_t size)
{
	uintptr_t bad = memtest_range(base, size);

	if (bad)
		printf("%s FAILED at %p\n", name, (void *)bad);
	else
		printf("%s ok\n", name);
}

static void quick_test(void)
{
	uint32_t bits = memtest_data_bus((volatile uint32_t *)DDR_BASE);
	uintptr_t offset;

	if (bits)
		printf("data bus FAILED, bits 0x%08lx\n", bits);
	else
		printf("data bus ok\n");

	offset = memtest_addr_bus(DDR_BASE, DDR_SIZE);
	if (offset)
		printf("address bus FAILED at offset %p\n", (void *)offset);
	else
		printf("address bus ok\n");

	report_range("first 16 MiB", DDR_BASE, EDGE);
	report_range("last 16 MiB", DDR_BASE + DDR_SIZE - EDGE, EDGE);
}

static void full_test(void)
{
	for (uint32_t done = 0; done < DDR_SIZE; done += CHUNK) {
		uintptr_t bad = memtest_range(DDR_BASE + done, CHUNK);

		if (bad) {
			printf("full test FAILED at %p\n", (void *)bad);
			return;
		}
		printf("%lu MiB ok\n", (done + CHUNK) >> 20);
	}
	printf("full test ok\n");
}

int main(void)
{
	uint32_t sctlr;

	/* start.S has cleared M, C and I: this shows the bits it left alone. */
	__asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));

	clock_init();
	uart_init();
	exceptions_init();
	timer_init();

	printf("sctlr 0x%08lx\n", sctlr);
	printf("mdctl 0x%08lx\n", MDCTL);
	printf("mdasp 0x%08lx\n", MDASP);

	calibrate();
	quick_test();

	printf("send f to test all 512 MiB\n");
	for (;;)
		if (uart_getc() == 'f')
			full_test();
}

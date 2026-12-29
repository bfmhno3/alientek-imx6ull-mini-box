#include <stdint.h>

#include "clock.h"
#include "io.h"
#include "irq.h"
#include "printf.h"
#include "timer.h"
#include "uart.h"

#define CCM_CCGR1 REG32(0x020C406C)
#define IOMUXC_MUX_GPIO1_IO03 REG32(0x020E0068)
#define IOMUXC_PAD_GPIO1_IO03 REG32(0x020E02F4)
#define GPIO1_DR REG32(0x0209C000)
#define GPIO1_GDIR REG32(0x0209C004)

#define LED (1u << 3)
#define HZ 100

static void led_init(void)
{
	CCM_CCGR1 |= 3u << 26; /* CG13: GPIO1 clock always on */
	IOMUXC_MUX_GPIO1_IO03 = 5;
	IOMUXC_PAD_GPIO1_IO03 = 0x10B0;
	GPIO1_DR |= LED; /* active low: start with the LED off */
	GPIO1_GDIR |= LED;
}

/* Sleep until the tick counter reaches a value; safe across wraparound. */
static void wait_tick(uint32_t tick)
{
	while ((int32_t)(ticks() - tick) < 0)
		__asm__ volatile("wfi");
}

int main(void)
{
	uint32_t start, tick;

	clock_init();
	uart_init();
	exceptions_init();
	gic_init();
	led_init();
	timer_init();
	tick_init(HZ);
	irq_enable();

	/* Measure the tick against the free-running counter. */
	tick = ticks() + 1;
	wait_tick(tick);
	start = time_us();
	wait_tick(tick + HZ);
	printf("%d ticks = %lu us\n", HZ, time_us() - start);

	/* And the other way round. */
	tick = ticks();
	delay_us(500000);
	printf("delay 500000 = %lu ticks\n", ticks() - tick);

	tick = ticks();
	for (uint32_t half = 1;; half++) {
		wait_tick(tick + half * (HZ / 2));
		GPIO1_DR ^= LED;
		if (half % 2 == 0)
			printf("uptime %lu\n", half / 2);
	}
}

#include <stdint.h>

#include "clock.h"
#include "io.h"
#include "irq.h"
#include "printf.h"
#include "uart.h"

#define CCM_CCGR1 REG32(0x020C406C)
#define IOMUXC_MUX_GPIO1_IO03 REG32(0x020E0068)
#define IOMUXC_PAD_GPIO1_IO03 REG32(0x020E02F4)
#define GPIO1_DR REG32(0x0209C000)
#define GPIO1_GDIR REG32(0x0209C004)
/* TODO(lab): define the IOMUXC and GPIO1 registers for KEY0 */

#define LED (1u << 3)
#define KEY (1u << 18)

/* TODO(lab): use the GIC interrupt ID of GPIO1 pin 18 */
#define KEY_IRQ 0

static volatile uint32_t presses;

static void led_init(void)
{
	IOMUXC_MUX_GPIO1_IO03 = 5;
	IOMUXC_PAD_GPIO1_IO03 = 0x10B0;
	GPIO1_DR |= LED; /* active low: start with the LED off */
	GPIO1_GDIR |= LED;
}

static void key_init(void)
{
	/* TODO(lab): mux the KEY0 pad to GPIO and enable its pull-up */
	/* TODO(lab): make it an input that interrupts on the falling edge */
}

static void key_handler(void)
{
	/* TODO(lab): acknowledge the interrupt in the GPIO block */
	/* TODO(lab): toggle the LED and count the press */
}

/* noinline, noclone: the labels must appear exactly once. */
static void __attribute__((noinline, noclone)) trigger_undefined(void)
{
	__asm__ volatile(".global test_udf\n"
			 "test_udf:\n\t"
			 "udf #0");
}

/* ldm from an unaligned address always faults while the MMU is off. */
static void __attribute__((noinline, noclone)) trigger_abort(void)
{
	__asm__ volatile(".global test_abort\n"
			 "test_abort:\n\t"
			 "ldm %0, {r0, r1}"
			 :
			 : "r"(0x00908001)
			 : "r0", "r1", "memory");
}

int main(void)
{
	uint32_t seen = 0;

	clock_init();
	uart_init();
	exceptions_init();
	gic_init();

	CCM_CCGR1 |= 3u << 26; /* CG13: GPIO1 clock always on */
	led_init();
	key_init();
	gic_enable(KEY_IRQ, 0xA0, key_handler);
	irq_enable();

	printf("ready\n");

	for (;;) {
		if (presses != seen) {
			seen = presses;
			printf("key: %lu\n", seen);
		}

		if (uart_rx_ready()) {
			switch (uart_getc()) {
			case 'u':
				trigger_undefined();
				break;
			case 'a':
				trigger_abort();
				break;
			}
		}
	}
}

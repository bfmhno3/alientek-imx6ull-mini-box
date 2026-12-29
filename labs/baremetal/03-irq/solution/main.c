#include <stdint.h>

#include "clock.h"
#include "io.h"
#include "irq.h"
#include "printf.h"
#include "uart.h"

#define CCM_CCGR1 REG32(0x020C406C)
#define IOMUXC_MUX_GPIO1_IO03 REG32(0x020E0068)
#define IOMUXC_PAD_GPIO1_IO03 REG32(0x020E02F4)
/* KEY0 sits on the UART1_CTS_B pad. */
#define IOMUXC_MUX_UART1_CTS_B REG32(0x020E008C)
#define IOMUXC_PAD_UART1_CTS_B REG32(0x020E0318)
#define GPIO1_DR REG32(0x0209C000)
#define GPIO1_GDIR REG32(0x0209C004)
#define GPIO1_ICR2 REG32(0x0209C010)
#define GPIO1_IMR REG32(0x0209C014)
#define GPIO1_ISR REG32(0x0209C018)

#define LED (1u << 3)
#define KEY (1u << 18)

/* SPI 67: the combined interrupt of GPIO1 pins 16 to 31 */
#define GPIO1_16_31_IRQ 99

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
	IOMUXC_MUX_UART1_CTS_B = 5;	  /* ALT5: GPIO1_IO18 */
	IOMUXC_PAD_UART1_CTS_B = 0x1F080; /* hysteresis, 22K pull-up */
	GPIO1_GDIR &= ~KEY;

	/* ICR2 holds 2 bits per pin from 16 up; 3 is the falling edge. */
	GPIO1_ICR2 = (GPIO1_ICR2 & ~(3u << 4)) | (3u << 4);
	GPIO1_ISR = KEY; /* write 1 to clear anything already pending */
	GPIO1_IMR |= KEY;
}

static void key_handler(void)
{
	/* Clear the source first, or the interrupt fires again at once. */
	GPIO1_ISR = KEY;
	GPIO1_DR ^= LED;
	presses++;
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
	gic_enable(GPIO1_16_31_IRQ, 0xA0, key_handler);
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

#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(addr))

/* TODO(lab): define the CCM, IOMUXC and GPIO1 registers you need */

static void delay(uint32_t n)
{
	volatile uint32_t i; /* volatile keeps the counter on the stack */

	for (i = 0; i < n; i++)
		;
}

int main(void)
{
	/* TODO(lab): enable the GPIO1 clock */
	/* TODO(lab): mux the GPIO1_IO03 pad to GPIO and set its pad control */
	/* TODO(lab): make GPIO1_IO03 an output with the LED off */

	for (;;) {
		/* TODO(lab): toggle the LED */
		delay(2000000);
	}
}

#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(addr))

#define CCM_CCGR1 REG32(0x020C406C)
#define IOMUXC_MUX_GPIO1_IO03 REG32(0x020E0068)
#define IOMUXC_PAD_GPIO1_IO03 REG32(0x020E02F4)
#define GPIO1_DR REG32(0x0209C000)
#define GPIO1_GDIR REG32(0x0209C004)

#define LED (1u << 3)

static void delay(uint32_t n)
{
	volatile uint32_t i; /* volatile keeps the counter on the stack */

	for (i = 0; i < n; i++)
		;
}

int main(void)
{
	CCM_CCGR1 |= 3u << 26;	   /* CG13: GPIO1 clock always on */
	IOMUXC_MUX_GPIO1_IO03 = 5; /* ALT5: GPIO1_IO03 */
	IOMUXC_PAD_GPIO1_IO03 = 0x10B0;

	GPIO1_DR |= LED; /* active low: start with the LED off */
	GPIO1_GDIR |= LED;

	for (;;) {
		GPIO1_DR ^= LED;
		delay(2000000);
	}
}

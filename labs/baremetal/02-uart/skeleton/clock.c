/* Reference manual chapter 18, "Clock Controller Module". */
#include "clock.h"
#include "io.h"

/* TODO(lab): define the CCM and CCM_ANALOG registers you need */

void clock_init(void)
{
	/* TODO(lab): enable PLL3 without reprogramming it */
	/* TODO(lab): run the ARM core at 396 MHz, switching it safely */
	/* TODO(lab): PERCLK = 24 MHz crystal */
	/* TODO(lab): UART root = 80 MHz */
}

uint32_t clock_arm_hz(void)
{
	/* TODO(lab): compute the rate from the registers */
	return 0;
}

uint32_t clock_ipg_hz(void)
{
	/* TODO(lab): compute the rate from the registers */
	return 0;
}

uint32_t clock_perclk_hz(void)
{
	/* TODO(lab): compute the rate from the registers */
	return 0;
}

uint32_t clock_uart_hz(void)
{
	/* TODO(lab): compute the rate from the registers */
	return 0;
}

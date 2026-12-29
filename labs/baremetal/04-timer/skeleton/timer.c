/* Reference manual chapters 30 (GPT) and 24 (EPIT). */
#include "timer.h"
#include "clock.h"
#include "io.h"
#include "irq.h"

/* TODO(lab): define the CCM, GPT1 and EPIT1 registers you need */

void timer_init(void)
{
	/* TODO(lab): enable the GPT1 clocks */
	/* TODO(lab): make GPT1 count freely at 1 MHz */
}

uint32_t time_us(void)
{
	/* TODO(lab): read the counter */
	return 0;
}

void delay_us(uint32_t us)
{
	/* TODO(lab): wait, and keep working when the counter wraps */
	(void)us;
}

void tick_init(uint32_t hz)
{
	/* TODO(lab): enable the EPIT1 clock */
	/* TODO(lab): interrupt hz times a second, register a handler */
	(void)hz;
}

uint32_t ticks(void)
{
	/* TODO(lab): return the number of ticks so far */
	return 0;
}

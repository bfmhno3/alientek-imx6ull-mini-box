/* Reference manual chapters 30 (GPT) and 24 (EPIT). */
#include "timer.h"
#include "clock.h"
#include "io.h"
#include "irq.h"

#define CCM_CCGR1 REG32(0x020C406C)

#define GPT1_CR REG32(0x02098000)
#define GPT1_PR REG32(0x02098004)
#define GPT1_SR REG32(0x02098008)
#define GPT1_IR REG32(0x0209800C)
#define GPT1_CNT REG32(0x02098024)

#define GPT_CR_EN (1u << 0)
#define GPT_CR_ENMOD (1u << 1)
#define GPT_CR_WAITEN (1u << 3)
#define GPT_CR_CLKSRC_HIGHFREQ (2u << 6) /* PERCLK */
#define GPT_CR_FRR (1u << 9)
#define GPT_CR_SWR (1u << 15)

#define EPIT1_CR REG32(0x020D0000)
#define EPIT1_SR REG32(0x020D0004)
#define EPIT1_LR REG32(0x020D0008)
#define EPIT1_CMPR REG32(0x020D000C)

#define EPIT_CR_EN (1u << 0)
#define EPIT_CR_ENMOD (1u << 1)
#define EPIT_CR_OCIEN (1u << 2)
#define EPIT_CR_RLD (1u << 3)
#define EPIT_CR_IOVW (1u << 17)
#define EPIT_CR_WAITEN (1u << 19)
#define EPIT_CR_CLKSRC_HIGHFREQ (2u << 24) /* PERCLK */

#define EPIT1_IRQ 88 /* SPI 56 */

static volatile uint32_t tick_count;

void timer_init(void)
{
	CCM_CCGR1 |= 0xfu << 20; /* CG10, CG11: GPT1 bus and serial clocks */

	/* The order of reference manual section 30.5.1 */
	GPT1_CR &= ~GPT_CR_EN;
	GPT1_IR = 0;
	GPT1_CR = GPT_CR_SWR;
	while (GPT1_CR & GPT_CR_SWR)
		;
	GPT1_PR = clock_perclk_hz() / 1000000 - 1;
	GPT1_CR =
	    GPT_CR_FRR | GPT_CR_CLKSRC_HIGHFREQ | GPT_CR_WAITEN | GPT_CR_ENMOD;
	GPT1_SR = 0x3f;
	GPT1_CR |= GPT_CR_EN;
}

uint32_t time_us(void)
{
	return GPT1_CNT;
}

void delay_us(uint32_t us)
{
	uint32_t start = time_us();

	/* The unsigned difference stays right when the counter wraps. */
	while (time_us() - start < us)
		;
}

static void tick_handler(void)
{
	EPIT1_SR = 1; /* write 1 to clear the compare flag */
	tick_count++;
}

void tick_init(uint32_t hz)
{
	CCM_CCGR1 |= 3u << 12; /* CG6: EPIT1 */

	EPIT1_CR = 0;
	EPIT1_CR = EPIT_CR_CLKSRC_HIGHFREQ | EPIT_CR_WAITEN | EPIT_CR_IOVW |
		   EPIT_CR_RLD | EPIT_CR_OCIEN | EPIT_CR_ENMOD;
	/* Counts down from LR; the compare event fires at 0. */
	EPIT1_LR = clock_perclk_hz() / hz - 1;
	EPIT1_CMPR = 0;
	EPIT1_SR = 1;
	gic_enable(EPIT1_IRQ, 0xA0, tick_handler);
	EPIT1_CR |= EPIT_CR_EN;
}

uint32_t ticks(void)
{
	return tick_count;
}

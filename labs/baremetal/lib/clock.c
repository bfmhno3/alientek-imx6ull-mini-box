/*
 * The CCM and CCM_ANALOG parts of the clock tree that the labs need.
 * Reference manual chapter 18.
 */
#include "clock.h"
#include "io.h"

#define CCM_CCSR REG32(0x020C400C)
#define CCM_CACRR REG32(0x020C4010)
#define CCM_CBCDR REG32(0x020C4014)
#define CCM_CBCMR REG32(0x020C4018)
#define CCM_CSCMR1 REG32(0x020C401C)
#define CCM_CSCDR1 REG32(0x020C4024)
#define CCM_CDHIPR REG32(0x020C4048)

/* A write to base + 4 sets bits, a write to base + 8 clears them. */
#define PLL_ARM REG32(0x020C8000)
#define PLL_ARM_SET REG32(0x020C8004)
#define PLL_ARM_CLR REG32(0x020C8008)
#define PLL_USB1_SET REG32(0x020C8014)
#define PLL_USB1_CLR REG32(0x020C8018)
#define PLL_USB1 REG32(0x020C8010)
#define PFD_528 REG32(0x020C8100)

#define PLL_LOCK (1u << 31)
#define PLL_BYPASS (1u << 16)
#define PLL_ENABLE (1u << 13)
#define PLL_USB1_POWER (1u << 12)

#define CCSR_PLL1_SW_CLK_SEL (1u << 2)
#define CCSR_STEP_SEL (1u << 8)
#define CDHIPR_ARM_PODF_BUSY (1u << 16)
#define CBCDR_PERIPH_CLK_SEL (1u << 25)
#define CSCMR1_PERCLK_CLK_SEL (1u << 6)
#define CSCDR1_UART_CLK_SEL (1u << 6)

#define OSC_HZ 24000000u
#define PLL2_HZ 528000000u
#define PLL3_HZ 480000000u
#define ARM_PLL_DIV 66u

static void pll3_enable(void)
{
	/*
	 * The boot ROM already uses this PLL for USB downloads, so only set
	 * bits and never reprogram it.
	 */
	PLL_USB1_SET = PLL_ENABLE | PLL_USB1_POWER;
	while (!(PLL_USB1 & PLL_LOCK))
		;
	PLL_USB1_CLR = PLL_BYPASS;
}

/*
 * 396 MHz, not 528: the operating points in imx6ull.dtsi need 1.175 V for
 * 528 MHz and this code does not touch the regulators.
 */
static void arm_clock_init(void)
{
	/* Run the core from the 24 MHz crystal while PLL1 is changed. */
	CCM_CCSR &= ~CCSR_STEP_SEL;
	CCM_CCSR |= CCSR_PLL1_SW_CLK_SEL;

	/* 24 MHz * 66 / 2 = 792 MHz. Writing 0 to bit 12 powers it up. */
	PLL_ARM = PLL_ENABLE | PLL_BYPASS | ARM_PLL_DIV;
	while (!(PLL_ARM & PLL_LOCK))
		;
	PLL_ARM_CLR = PLL_BYPASS;

	CCM_CACRR = 1; /* divide by 2 */
	while (CCM_CDHIPR & CDHIPR_ARM_PODF_BUSY)
		;

	CCM_CCSR &= ~CCSR_PLL1_SW_CLK_SEL;
}

void clock_init(void)
{
	pll3_enable();
	arm_clock_init();

	/* PERCLK = 24 MHz crystal / 1 */
	CCM_CSCMR1 = (CCM_CSCMR1 & ~0x3fu) | CSCMR1_PERCLK_CLK_SEL;

	/* UART root = PLL3 / 6 / 1 = 80 MHz */
	CCM_CSCDR1 &= ~(CSCDR1_UART_CLK_SEL | 0x3fu);
}

uint32_t clock_arm_hz(void)
{
	uint32_t pll1;

	if (CCM_CCSR & CCSR_PLL1_SW_CLK_SEL) {
		if (CCM_CCSR & CCSR_STEP_SEL)
			return 0;
		pll1 = OSC_HZ;
	} else if (PLL_ARM & PLL_BYPASS) {
		pll1 = OSC_HZ;
	} else {
		pll1 = OSC_HZ / 2 * (PLL_ARM & 0x7f);
	}

	return pll1 / ((CCM_CACRR & 7) + 1);
}

/* PFD output = PLL2 * 18 / FRAC */
static uint32_t pll2_pfd_hz(int pfd)
{
	uint32_t frac = (PFD_528 >> (8 * pfd)) & 0x3f;

	return frac ? PLL2_HZ / frac * 18 : 0;
}

uint32_t clock_ipg_hz(void)
{
	uint32_t cbcdr = CCM_CBCDR;
	uint32_t periph;

	/* The alternative PERIPH_CLK2 path is not used by these labs. */
	if (cbcdr & CBCDR_PERIPH_CLK_SEL)
		return 0;

	switch ((CCM_CBCMR >> 18) & 3) {
	case 0:
		periph = PLL2_HZ;
		break;
	case 1:
		periph = pll2_pfd_hz(2);
		break;
	case 2:
		periph = pll2_pfd_hz(0);
		break;
	default:
		periph = pll2_pfd_hz(2) / 2;
		break;
	}

	return periph / (((cbcdr >> 10) & 7) + 1) / (((cbcdr >> 8) & 3) + 1);
}

uint32_t clock_perclk_hz(void)
{
	uint32_t cscmr1 = CCM_CSCMR1;
	uint32_t root =
	    (cscmr1 & CSCMR1_PERCLK_CLK_SEL) ? OSC_HZ : clock_ipg_hz();

	return root / ((cscmr1 & 0x3f) + 1);
}

uint32_t clock_uart_hz(void)
{
	uint32_t cscdr1 = CCM_CSCDR1;
	uint32_t root = (cscdr1 & CSCDR1_UART_CLK_SEL) ? OSC_HZ : PLL3_HZ / 6;

	return root / ((cscdr1 & 0x3f) + 1);
}

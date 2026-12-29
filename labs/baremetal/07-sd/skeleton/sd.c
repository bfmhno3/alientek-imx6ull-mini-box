/*
 * Reference manual chapter 58 (uSDHC) and the SD Physical Layer Simplified
 * Specification. Reads only, USDHC1 only.
 */
#include "sd.h"
#include "io.h"
#include "timer.h"

#define CCM_CSCMR1 REG32(0x020C401C)
#define CCM_CSCDR1 REG32(0x020C4024)
#define CCM_CCGR6 REG32(0x020C4080)

#define IOMUXC_MUX_SD1_CMD REG32(0x020E01BC)
#define IOMUXC_MUX_SD1_CLK REG32(0x020E01C0)
#define IOMUXC_MUX_SD1_DATA(n) REG32(0x020E01C4 + 4 * (n))
#define IOMUXC_PAD_SD1_CMD REG32(0x020E0448)
#define IOMUXC_PAD_SD1_CLK REG32(0x020E044C)
#define IOMUXC_PAD_SD1_DATA(n) REG32(0x020E0450 + 4 * (n))

#define USDHC1(off) REG32(0x02190000 + (off))
#define SYS_CTRL USDHC1(0x2C)

/* TODO(lab): define the other uSDHC registers you need */

#define SYS_RSTA (1u << 24)

/* TODO(lab): define the other bits you need */

#define BLOCK_WORDS (SD_BLOCK_SIZE / 4)
#define TIMEOUT_US 500000

static bool sdhc;

/* Wait until the masked bits of a register read as want. */
static int wait_bits(volatile uint32_t *reg, uint32_t mask, uint32_t want)
{
	uint32_t start = time_us();

	while ((*reg & mask) != want)
		if (time_us() - start > TIMEOUT_US)
			return SD_ERR_TIMEOUT;

	return 0;
}

/*
 * TODO(lab): write a function that sends one command and waits for the
 * response, and another that changes the card clock.
 */

static void pins_and_clock_init(void)
{
	CCM_CCGR6 |= 3u << 2; /* CG1: USDHC1 */
	/* Root clock: PLL2 PFD2 (396 MHz) / 2 */
	CCM_CSCMR1 &= ~(1u << 16);
	CCM_CSCDR1 = (CCM_CSCDR1 & ~(7u << 11)) | (1u << 11);

	IOMUXC_MUX_SD1_CMD = 0; /* ALT0 */
	IOMUXC_MUX_SD1_CLK = 0;
	IOMUXC_PAD_SD1_CMD = 0x17059; /* as in the mainline EVK dts */
	IOMUXC_PAD_SD1_CLK = 0x10059;
	for (int i = 0; i < 4; i++) {
		IOMUXC_MUX_SD1_DATA(i) = 0;
		IOMUXC_PAD_SD1_DATA(i) = 0x17059;
	}
}

int sd_init(void)
{
	int err;

	pins_and_clock_init();

	SYS_CTRL |= SYS_RSTA;
	err = wait_bits(&SYS_CTRL, SYS_RSTA, 0);
	if (err)
		return err;

	/*
	 * TODO(lab): start the card clock below 400 kHz, bring the card to the
	 * transfer state, then raise the clock. Return SD_ERR_NO_CARD if the
	 * slot is empty.
	 */
	sdhc = false;
	return SD_ERR_CMD;
}

int sd_read(uint32_t lba, uint32_t count, void *buf)
{
	/*
	 * TODO(lab): read count blocks starting at lba into buf, for both card
	 * addressing modes and any count.
	 */
	(void)lba;
	(void)count;
	(void)buf;
	return SD_ERR_DATA;
}

bool sd_is_sdhc(void)
{
	return sdhc;
}

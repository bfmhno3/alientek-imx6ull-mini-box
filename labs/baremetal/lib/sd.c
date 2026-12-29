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
#define BLK_ATT USDHC1(0x04)
#define CMD_ARG USDHC1(0x08)
#define CMD_XFR_TYP USDHC1(0x0C)
#define CMD_RSP0 USDHC1(0x10)
#define DATA_PORT USDHC1(0x20)
#define PRES_STATE USDHC1(0x24)
#define PROT_CTRL USDHC1(0x28)
#define SYS_CTRL USDHC1(0x2C)
#define INT_STATUS USDHC1(0x30)
#define INT_STATUS_EN USDHC1(0x34)
#define WTMK_LVL USDHC1(0x44)
#define MIX_CTRL USDHC1(0x48)
#define VEND_SPEC USDHC1(0xC0)

#define PRES_CIHB (1u << 0)  /* command line busy */
#define PRES_CDIHB (1u << 1) /* data lines busy */
#define PRES_SDSTB (1u << 3) /* card clock stable */

/* Reserved, 1 after reset. QEMU also wants bit 0 set for a stable clock. */
#define SYS_RESERVED 0xFu
#define SYS_CLOCK_FIELDS 0x000FFFF0u /* DTOCV, SDCLKFS, DVS */
#define SYS_SDCLKFS(x) ((uint32_t)(x) << 8)
#define SYS_DVS(x) ((uint32_t)(x) << 4)
#define SYS_DTOCV_MAX (0xEu << 16)
#define SYS_RSTA (1u << 24)
#define SYS_RSTC (1u << 25)
#define SYS_RSTD (1u << 26)
#define SYS_INITA (1u << 27)

#define INT_CC (1u << 0)  /* command complete */
#define INT_TC (1u << 1)  /* transfer complete */
#define INT_BRR (1u << 5) /* buffer read ready */
#define INT_CTOE (1u << 16)
#define INT_CMD_ERRORS 0x000F0000u
#define INT_DATA_ERRORS 0x01700000u

#define XFR_CMD(n) ((uint32_t)(n) << 24)
#define XFR_DPSEL (1u << 21)
#define XFR_CICEN (1u << 20)
#define XFR_CCCEN (1u << 19)
#define XFR_RSP_136 (1u << 16)
#define XFR_RSP_48 (2u << 16)
#define XFR_RSP_48_BUSY (3u << 16)

/* The response formats of the SD specification */
#define RSP_NONE 0
#define RSP_R1 (XFR_RSP_48 | XFR_CCCEN | XFR_CICEN)
#define RSP_R1B (XFR_RSP_48_BUSY | XFR_CCCEN | XFR_CICEN)
#define RSP_R2 (XFR_RSP_136 | XFR_CCCEN)
#define RSP_R3 XFR_RSP_48
#define RSP_R6 RSP_R1
#define RSP_R7 RSP_R1

#define MIX_BCEN (1u << 1)   /* block count enable */
#define MIX_AC12EN (1u << 2) /* send CMD12 after the last block */
#define MIX_DTDSEL_READ (1u << 4)
#define MIX_MSBSEL (1u << 5)	/* multiple blocks */
#define MIX_RESERVED (1u << 31) /* must stay 1 */

#define PROT_DTW_4BIT (1u << 1)
#define PROT_DTW_MASK (3u << 1)
#define VEND_FRC_SDCLK_ON (1u << 8)

#define ACMD41_HCS_AND_VOLTAGE 0x40300000u /* 3.2-3.4 V, SDHC supported */
#define OCR_READY (1u << 31)
#define OCR_CCS (1u << 30)

#define BLOCK_WORDS (SD_BLOCK_SIZE / 4)
#define MAX_BLOCKS 0xffffu
#define TIMEOUT_US 500000
#define ACMD41_TIMEOUT_US 1000000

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

/* Wait for any of the status bits; report an error bit among them. */
static int wait_status(uint32_t done, uint32_t errors, int error)
{
	uint32_t start = time_us();
	uint32_t status;

	do {
		status = INT_STATUS;
		if (status & errors)
			return (status & INT_CTOE) ? SD_ERR_TIMEOUT : error;
		if (time_us() - start > TIMEOUT_US)
			return SD_ERR_TIMEOUT;
	} while (!(status & done));

	return 0;
}

/* Send a command and wait for its response. flags: RSP_*, XFR_DPSEL */
static int command(uint32_t index, uint32_t arg, uint32_t flags)
{
	uint32_t inhibit = PRES_CIHB;
	int err;

	if ((flags & XFR_DPSEL) || (flags & (3u << 16)) == XFR_RSP_48_BUSY)
		inhibit |= PRES_CDIHB;
	err = wait_bits(&PRES_STATE, inhibit, 0);
	if (err)
		return err;

	INT_STATUS = 0xffffffff;
	CMD_ARG = arg;
	CMD_XFR_TYP = XFR_CMD(index) | flags; /* this starts the command */

	err = wait_status(INT_CC, INT_CMD_ERRORS, SD_ERR_CMD);
	if (err) {
		SYS_CTRL |= SYS_RSTC;
		wait_bits(&SYS_CTRL, SYS_RSTC, 0);
	}
	return err;
}

/* An application command is announced with CMD55. */
static int app_command(uint32_t rca, uint32_t index, uint32_t arg,
		       uint32_t flags)
{
	int err = command(55, rca, RSP_R1);

	return err ? err : command(index, arg, flags);
}

/* The USDHC1 root clock is 198 MHz; SD clock = 198 MHz / prescaler / divisor.
 */
static int set_card_clock(uint32_t sdclkfs, uint32_t dvs)
{
	VEND_SPEC &= ~VEND_FRC_SDCLK_ON;
	SYS_CTRL = (SYS_CTRL & ~SYS_CLOCK_FIELDS) | SYS_DTOCV_MAX |
		   SYS_SDCLKFS(sdclkfs) | SYS_DVS(dvs) | SYS_RESERVED;
	return wait_bits(&PRES_STATE, PRES_SDSTB, PRES_SDSTB);
}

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

/* Bring the card from power-up to the transfer state (SD spec, figure 4-1). */
static int card_init(void)
{
	uint32_t start, ocr, rca;
	int err;

	err = command(0, 0, RSP_NONE); /* go idle */
	if (err)
		return err;
	/* CMD8: voltage check, echoes the pattern on a version 2 card. */
	if (command(8, 0x1AA, RSP_R7))
		return SD_ERR_NO_CARD;
	if ((CMD_RSP0 & 0xfff) != 0x1AA)
		return SD_ERR_CMD;

	/* ACMD41 until the card has finished powering up. */
	start = time_us();
	do {
		err = app_command(0, 41, ACMD41_HCS_AND_VOLTAGE, RSP_R3);
		if (err)
			return err;
		ocr = CMD_RSP0;
		if (time_us() - start > ACMD41_TIMEOUT_US)
			return SD_ERR_TIMEOUT;
	} while (!(ocr & OCR_READY));
	sdhc = ocr & OCR_CCS;

	err = command(2, 0, RSP_R2); /* card identification */
	if (err)
		return err;
	err = command(3, 0, RSP_R6); /* ask for a relative address */
	if (err)
		return err;
	rca = CMD_RSP0 & 0xffff0000;
	err = command(7, rca, RSP_R1B); /* select the card */
	if (err)
		return err;

	err = app_command(rca, 6, 2, RSP_R1); /* 4-bit bus */
	if (err)
		return err;
	PROT_CTRL = (PROT_CTRL & ~PROT_DTW_MASK) | PROT_DTW_4BIT;

	return command(16, SD_BLOCK_SIZE, RSP_R1); /* block length */
}

int sd_init(void)
{
	int err;

	pins_and_clock_init();

	SYS_CTRL |= SYS_RSTA;
	err = wait_bits(&SYS_CTRL, SYS_RSTA, 0);
	if (err)
		return err;
	INT_STATUS_EN =
	    INT_CC | INT_TC | INT_BRR | INT_CMD_ERRORS | INT_DATA_ERRORS;
	MIX_CTRL = MIX_RESERVED;

	/* Identification runs below 400 kHz: 198 MHz / 256 / 2. */
	err = set_card_clock(0x80, 1);
	if (err)
		return err;
	/* 80 clocks before the first command */
	SYS_CTRL |= SYS_INITA;
	err = wait_bits(&SYS_CTRL, SYS_INITA, 0);
	if (err)
		return err;

	err = card_init();
	if (err)
		return err;

	/* Default speed: 198 MHz / 8 = 24.75 MHz */
	return set_card_clock(0x04, 0);
}

/* One command, up to MAX_BLOCKS blocks. */
static int read_blocks(uint32_t lba, uint32_t count, uint32_t *dest)
{
	uint32_t mix = MIX_RESERVED | MIX_DTDSEL_READ | MIX_BCEN;
	uint32_t index = 17; /* read single block */
	int err;

	if (count > 1) {
		mix |= MIX_MSBSEL | MIX_AC12EN;
		index = 18; /* read multiple blocks */
	}

	err = wait_bits(&PRES_STATE, PRES_CDIHB, 0);
	if (err)
		return err;
	BLK_ATT = (count << 16) | SD_BLOCK_SIZE;
	/* Signal "buffer ready" when a whole block is in the FIFO. */
	WTMK_LVL = BLOCK_WORDS;
	MIX_CTRL = mix;
	err = command(index, sdhc ? lba : lba * SD_BLOCK_SIZE,
		      RSP_R1 | XFR_DPSEL);
	if (err)
		return err;

	while (count--) {
		err = wait_status(INT_BRR, INT_DATA_ERRORS, SD_ERR_DATA);
		if (err)
			return err;
		/*
		 * Clear the flag before emptying the FIFO. Afterwards the flag
		 * of the next block may already be set, and clearing it then
		 * loses that block.
		 */
		INT_STATUS = INT_BRR;
		for (int i = 0; i < BLOCK_WORDS; i++)
			*dest++ = DATA_PORT;
	}

	return wait_status(INT_TC, INT_DATA_ERRORS, SD_ERR_DATA);
}

int sd_read(uint32_t lba, uint32_t count, void *buf)
{
	uint32_t *dest = buf;

	while (count) {
		uint32_t n = count < MAX_BLOCKS ? count : MAX_BLOCKS;
		int err = read_blocks(lba, n, dest);

		if (err) {
			SYS_CTRL |= SYS_RSTC | SYS_RSTD;
			wait_bits(&SYS_CTRL, SYS_RSTC | SYS_RSTD, 0);
			return err;
		}
		lba += n;
		count -= n;
		dest += n * BLOCK_WORDS;
	}

	return 0;
}

bool sd_is_sdhc(void)
{
	return sdhc;
}

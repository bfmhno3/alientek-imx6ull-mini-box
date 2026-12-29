/*
 * SPDX-License-Identifier: GPL-2.0+
 * Copyright (C) 2016 Freescale Semiconductor, Inc.
 *
 * mmdc_do_dqs_calibration() from U-Boot v2026.10, arch/arm/mach-imx/mx6/ddr.c,
 * reduced to one PHY, chip select 0 and a 16-bit bus. Reference manual sections
 * 35.11.3 to 35.11.5.
 */

#include "mmdc.h"
#include "io.h"
#include "timer.h"

#define MMDC_BASE 0x021B0000
#define MDPDC REG32(MMDC_BASE + 0x004)
#define MDMISC REG32(MMDC_BASE + 0x018)
#define MDSCR REG32(MMDC_BASE + 0x01C)
#define MDREF REG32(MMDC_BASE + 0x020)
#define MAPSR REG32(MMDC_BASE + 0x404)
#define MPDGCTRL0 REG32(MMDC_BASE + 0x83C)
#define MPRDDLCTL REG32(MMDC_BASE + 0x848)
#define MPWRDLCTL REG32(MMDC_BASE + 0x850)
#define MPRDDLHWCTL REG32(MMDC_BASE + 0x860)
#define MPWRDLHWCTL REG32(MMDC_BASE + 0x864)
#define MPDGHWST0 REG32(MMDC_BASE + 0x87C)
#define MPDGHWST1 REG32(MMDC_BASE + 0x880)
#define MPPDCMPR1 REG32(MMDC_BASE + 0x88C)
#define MPSWDAR0 REG32(MMDC_BASE + 0x894)
#define MPMUR0 REG32(MMDC_BASE + 0x8B8)

#define IOMUXC_PAD_DRAM_SDQS0 REG32(0x020E0280)
#define IOMUXC_PAD_DRAM_SDQS1 REG32(0x020E0284)
#define SDQS_PULL 0x7000u

#define MDSCR_CON_ACK (1u << 14)
/* CON_REQ, one refresh */
#define MDSCR_REFRESH 0x00008020u
/* CON_REQ, precharge all (A10 = 1) */
#define MDSCR_PRECHARGE_ALL 0x04008050u
#define MDREF_DISABLE 0x0000C000u
/* RALAT and WALAT at their maximum */
#define MDMISC_MAX_LATENCY ((7u << 6) | (3u << 16))

#define DG_RST_RD_FIFO (1u << 31)
#define DG_CMP_CYC (1u << 30)
#define DG_HW_EN (1u << 28)
#define DG_HW_ERR (1u << 12)
#define HW_DL_EN (1u << 4)
#define HW_DL_ERR 0xfu

#define DELAY_DEFAULT 0x40404040u
#define TIMEOUT_US 100000

/* Wait for the masked bits to read as want; note a timeout and carry on. */
static void wait_bits(volatile uint32_t *reg, uint32_t mask, uint32_t want,
		      uint32_t *errors)
{
	uint32_t start = time_us();

	while ((*reg & mask) != want) {
		if (time_us() - start > TIMEOUT_US) {
			*errors |= MMDC_CAL_TIMEOUT;
			return;
		}
	}
}

/* Send a command to the DRAM; the controller acknowledges it. */
static void command(uint32_t mdscr, uint32_t *errors)
{
	MDSCR = mdscr;
	wait_bits(&MDSCR, MDSCR_CON_ACK, MDSCR_CON_ACK, errors);
}

static void reset_read_fifos(uint32_t *errors)
{
	for (int i = 0; i < 2; i++) {
		MPDGCTRL0 |= DG_RST_RD_FIFO;
		wait_bits(&MPDGCTRL0, DG_RST_RD_FIFO, 0, errors);
	}
}

/*
 * Turn the upper boundary the hardware found for one byte into a setting:
 * reference manual section 35.11.3.1, steps 33 to 35.
 */
static uint32_t gating_delay(uint32_t status, uint32_t *errors)
{
	uint32_t upper = (status >> 16) & 0x7ff;
	uint32_t half_cycles = upper >> 7;

	if (half_cycles == 0) {
		*errors |= MMDC_CAL_GATING;
		return 0;
	}

	/* DG_DL_ABS_OFFSET in bits 6:0, DG_HC_DEL in bits 11:8 */
	return (upper & 0x7f) | ((half_cycles - 1) << 8);
}

static void calibrate_gating(uint32_t *errors)
{
	uint32_t byte0, byte1;

	reset_read_fifos(errors);
	MPDGCTRL0 |= DG_CMP_CYC; /* wait 32 cycles before comparing */
	MPDGCTRL0 |= DG_CMP_CYC | DG_HW_EN;
	wait_bits(&MPDGCTRL0, DG_HW_EN, 0, errors);
	if (MPDGCTRL0 & DG_HW_ERR)
		*errors |= MMDC_CAL_GATING;
	MPDGCTRL0 &= ~DG_CMP_CYC;

	byte0 = gating_delay(MPDGHWST0, errors);
	byte1 = gating_delay(MPDGHWST1, errors);
	MPDGCTRL0 = (MPDGCTRL0 & 0xf0000000) | byte0 | (byte1 << 16);
}

static void calibrate_read(uint32_t *errors)
{
	reset_read_fifos(errors);
	command(MDSCR_PRECHARGE_ALL, errors);
	MPRDDLHWCTL = 0x30;
	wait_bits(&MPRDDLHWCTL, HW_DL_EN, 0, errors);
	if (MPRDDLHWCTL & HW_DL_ERR)
		*errors |= MMDC_CAL_READ;
}

static void calibrate_write(uint32_t *errors)
{
	reset_read_fifos(errors);
	command(MDSCR_PRECHARGE_ALL, errors);
	MPWRDLCTL = DELAY_DEFAULT;
	MPMUR0 = 0x800; /* measure, so that the new delay takes effect */
	MPWRDLHWCTL = 0x30;
	wait_bits(&MPWRDLHWCTL, HW_DL_EN, 0, errors);
	if (MPWRDLHWCTL & HW_DL_ERR)
		*errors |= MMDC_CAL_WRITE;
}

uint32_t mmdc_calibrate(struct mmdc_cal *cal)
{
	uint32_t errors = 0;
	uint32_t mdpdc = MDPDC, mapsr = MAPSR, mdmisc = MDMISC, mdref = MDREF;
	uint32_t sdqs0 = IOMUXC_PAD_DRAM_SDQS0;
	uint32_t sdqs1 = IOMUXC_PAD_DRAM_SDQS1;
	struct mmdc_cal old = {MPDGCTRL0, MPRDDLCTL, MPWRDLCTL};

	/* Power saving and periodic refresh would disturb the measurements. */
	MDPDC &= ~0xff00u;
	MAPSR |= 1;
	IOMUXC_PAD_DRAM_SDQS0 |= SDQS_PULL;
	IOMUXC_PAD_DRAM_SDQS1 |= SDQS_PULL;
	MDMISC |= MDMISC_MAX_LATENCY;
	MDREF = MDREF_DISABLE;
	command(MDSCR_REFRESH, &errors);
	command(MDSCR_PRECHARGE_ALL, &errors);

	/* Write the pattern that all three calibrations compare against. */
	MPPDCMPR1 = 0x00ffff00;
	MPSWDAR0 |= 1;
	wait_bits(&MPSWDAR0, 1, 0, &errors);
	MPRDDLCTL = DELAY_DEFAULT;
	MPMUR0 = 0x800;

	calibrate_gating(&errors);
	calibrate_read(&errors);
	calibrate_write(&errors);
	reset_read_fifos(&errors);

	if (errors) {
		MPDGCTRL0 = old.gating;
		MPRDDLCTL = old.read;
		MPWRDLCTL = old.write;
		MPMUR0 = 0x800;
	}
	MDPDC = mdpdc;
	MAPSR = mapsr;
	MDMISC = mdmisc;
	IOMUXC_PAD_DRAM_SDQS0 = sdqs0;
	IOMUXC_PAD_DRAM_SDQS1 = sdqs1;
	MDREF = mdref;
	MDSCR = 0; /* leave configuration mode */

	cal->gating = MPDGCTRL0;
	cal->read = MPRDDLCTL;
	cal->write = MPWRDLCTL;
	return errors;
}

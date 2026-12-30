// SPDX-License-Identifier: GPL-2.0+
#include <asm/arch/clock.h>
#include <asm/arch/imx-regs.h>
#include <asm/arch/iomux.h>
#include <asm/io.h>

/*
 * The PHY takes its 50 MHz RMII clock from the SoC: route the internal ENET2
 * reference clock to the ENET2_TX_CLK pad. Unlike the EVK's code, this leaves
 * the PHY registers alone; on the SR8201F, register 31 selects the page.
 */
int board_enet_init(void)
{
	struct iomuxc *iomuxc = (struct iomuxc *)IOMUXC_BASE_ADDR;
	int ret;

	clrsetbits_le32(&iomuxc->gpr[1], IOMUX_GPR1_FEC2_MASK,
			IOMUX_GPR1_FEC2_CLOCK_MUX1_SEL_MASK);

	ret = enable_fec_anatop_clock(1, ENET_50MHZ);
	if (ret)
		return ret;

	enable_enet_clk(1);

	return 0;
}

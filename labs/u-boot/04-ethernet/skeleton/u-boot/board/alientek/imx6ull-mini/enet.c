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
	/*
	 * TODO(lab): IOMUXC_GPR1 and the ANATOP ENET PLL; see the reference
	 * manual and setup_fec() in board/nxp/mx6ullevk/mx6ullevk.c.
	 */
	return 0;
}

// SPDX-License-Identifier: GPL-2.0+
#include <asm/arch/clock.h>
#include <asm/arch/crm_regs.h>
#include <asm/arch/imx-regs.h>
#include <asm/arch/iomux.h>
#include <asm/arch/mx6-ddr.h>
#include <asm/arch/mx6-pins.h>
#include <asm/arch/sys_proto.h>
#include <asm/io.h>
#include <asm/mach-imx/iomux-v3.h>
#include <asm/sections.h>
#include <fsl_esdhc_imx.h>
#include <init.h>
#include <mmc.h>
#include <spl.h>

#define UART_PAD_CTRL                                                          \
	(PAD_CTL_PKE | PAD_CTL_PUE | PAD_CTL_PUS_100K_UP | PAD_CTL_SPEED_MED | \
	 PAD_CTL_DSE_40ohm | PAD_CTL_SRE_FAST | PAD_CTL_HYS)
#define USDHC_PAD_CTRL                                                         \
	(PAD_CTL_PKE | PAD_CTL_PUE | PAD_CTL_PUS_22K_UP | PAD_CTL_SPEED_LOW |  \
	 PAD_CTL_DSE_80ohm | PAD_CTL_SRE_FAST | PAD_CTL_HYS)

static const iomux_v3_cfg_t uart1_pads[] = {
    MX6_PAD_UART1_TX_DATA__UART1_DCE_TX | MUX_PAD_CTRL(UART_PAD_CTRL),
    MX6_PAD_UART1_RX_DATA__UART1_DCE_RX | MUX_PAD_CTRL(UART_PAD_CTRL),
};

static const iomux_v3_cfg_t usdhc1_pads[] = {
    MX6_PAD_SD1_CLK__USDHC1_CLK | MUX_PAD_CTRL(USDHC_PAD_CTRL),
    MX6_PAD_SD1_CMD__USDHC1_CMD | MUX_PAD_CTRL(USDHC_PAD_CTRL),
    MX6_PAD_SD1_DATA0__USDHC1_DATA0 | MUX_PAD_CTRL(USDHC_PAD_CTRL),
    MX6_PAD_SD1_DATA1__USDHC1_DATA1 | MUX_PAD_CTRL(USDHC_PAD_CTRL),
    MX6_PAD_SD1_DATA2__USDHC1_DATA2 | MUX_PAD_CTRL(USDHC_PAD_CTRL),
    MX6_PAD_SD1_DATA3__USDHC1_DATA3 | MUX_PAD_CTRL(USDHC_PAD_CTRL),
};

static struct fsl_esdhc_cfg usdhc1_cfg = {USDHC1_BASE_ADDR, 0, 4};

int board_mmc_getcd(struct mmc *mmc)
{
	return 1;
}

int board_mmc_init(struct bd_info *bis)
{
	imx_iomux_v3_setup_multiple_pads(usdhc1_pads, ARRAY_SIZE(usdhc1_pads));
	usdhc1_cfg.sdhc_clk = mxc_get_clock(MXC_ESDHC_CLK);

	return fsl_esdhc_initialize(bis, &usdhc1_cfg);
}

static const struct mx6ul_iomux_grp_regs grp_ioregs = {
    .grp_addds = 0x00000030,
    .grp_ddrmode_ctl = 0x00020000,
    .grp_b0ds = 0x00000030,
    .grp_ctlds = 0x00000030,
    .grp_b1ds = 0x00000030,
    .grp_ddrpke = 0x00000000,
    .grp_ddrmode = 0x00020000,
    .grp_ddr_type = 0x000c0000,
};

static const struct mx6ul_iomux_ddr_regs ddr_ioregs = {
    .dram_dqm0 = 0x00000030,
    .dram_dqm1 = 0x00000030,
    .dram_ras = 0x00000030,
    .dram_cas = 0x00000030,
    .dram_odt0 = 0x00000030,
    .dram_odt1 = 0x00000030,
    .dram_sdba2 = 0x00000000,
    .dram_sdclk_0 = 0x00000030,
    .dram_sdqs0 = 0x00000030,
    .dram_sdqs1 = 0x00000030,
    .dram_reset = 0x000c0030,
};

/*
 * The same values as in imximage.cfg. labs/baremetal/05-ddr measured all but
 * p0_mpwldectrl0 on this board; that one is the NXP EVK's.
 */
static const struct mx6_mmdc_calibration calibration = {
    .p0_mpwldectrl0 = 0x00000004,
    .p0_mpdgctrl0 = 0x0155014F,
    .p0_mprddlctl = 0x3F3F3235,
    .p0_mpwrdlctl = 0x3F3F4039,
};

static const struct mx6_ddr_sysinfo sysinfo = {
    .dsize = 0,
    .cs_density = 20,
    .ncs = 1,
    .rtt_wr = 2,
    .rtt_nom = 1,
    .walat = 0,
    .ralat = 5,
    .mif3_mode = 3,
    .bi_on = 1,
    .sde_to_rst = 0x10,
    .rst_to_cke = 0x23,
    .ddr_type = DDR_TYPE_DDR3,
    .refsel = 0,
    .refr = 1,
};

/* NT5CC256M16EP-EK: 256M x 16, times in units of 10 ps */
static const struct mx6_ddr3_cfg nt5cc256m16ep = {
    .mem_speed = 800,
    .density = 4,
    .width = 16,
    .banks = 8,
    .rowaddr = 15,
    .coladdr = 10,
    .pagesz = 2,
    .trcd = 1375,
    .trcmin = 4875,
    .trasmin = 3500,
};

static void ungate_clocks(void)
{
	struct mxc_ccm_reg *ccm = (struct mxc_ccm_reg *)CCM_BASE_ADDR;

	for (int i = 0; i < 7; i++)
		writel(0xffffffff, &ccm->CCGR0 + i);
}

void board_init_f(ulong dummy)
{
	ungate_clocks();
	arch_cpu_init();
	imx_iomux_v3_setup_multiple_pads(uart1_pads, ARRAY_SIZE(uart1_pads));
	timer_init();
	preloader_console_init();

	mx6ul_dram_iocfg(nt5cc256m16ep.width, &ddr_ioregs, &grp_ioregs);
	mx6_dram_cfg(&sysinfo, &calibration, &nt5cc256m16ep);

	memset(__bss_start, 0, __bss_end - __bss_start);
	board_init_r(NULL, 0);
}

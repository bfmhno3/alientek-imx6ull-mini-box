// SPDX-License-Identifier: GPL-2.0+
#include <asm/arch/imx-regs.h>
#include <asm/arch/sys_proto.h>
#include <asm/global_data.h>
#include <init.h>

DECLARE_GLOBAL_DATA_PTR;

/* From the geometry that the DCD or SPL wrote to the DDR controller */
int dram_init(void)
{
	gd->ram_size = imx_ddr_size();

	return 0;
}

/* Overridden by enet.c */
__weak int board_enet_init(void)
{
	return 0;
}

int board_init(void)
{
	gd->bd->bi_boot_params = CFG_SYS_SDRAM_BASE + 0x100;

	return board_enet_init();
}

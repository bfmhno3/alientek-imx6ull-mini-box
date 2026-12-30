# SPDX-License-Identifier: GPL-2.0+

obj-y := imx6ull-mini.o
ifdef CONFIG_XPL_BUILD
obj-y += spl.o
else
obj-$(CONFIG_FEC_MXC) += enet.o
endif

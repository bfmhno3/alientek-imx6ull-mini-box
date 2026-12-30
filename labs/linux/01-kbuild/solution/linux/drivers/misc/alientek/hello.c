// SPDX-License-Identifier: GPL-2.0-only
/* Say which board the kernel is running on. */
#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/init.h>
#include <linux/of.h>
#include <linux/printk.h>

static int __init hello_init(void)
{
	const char *model;
	int ret;

	ret = of_property_read_string(of_root, "model", &model);
	if (ret)
		return ret;

	pr_info("running on %s\n", model);
	return 0;
}
device_initcall(hello_init);

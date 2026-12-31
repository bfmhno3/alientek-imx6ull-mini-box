// SPDX-License-Identifier: GPL-2.0
/* The real-time counter in the low-power domain of the SNVS */
#include <linux/bits.h>
#include <linux/interrupt.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_wakeirq.h>
#include <linux/pm_wakeup.h>
#include <linux/regmap.h>
#include <linux/rtc.h>

/* Offsets from the node's "offset", where the low-power registers start */
#define LPCR 0x04     /* control */
#define LPSR 0x18     /* status */
#define LPSRTCMR 0x1c /* counter, bits 46:32 */
#define LPSRTCLR 0x20 /* counter, bits 31:0 */
#define LPTAR 0x24    /* alarm, in seconds */
#define LPPGDR 0x30   /* power glitch detector */

#define LPCR_SRTC_ENV BIT(0) /* the counter counts */
#define LPCR_LPTA_EN BIT(1)  /* the alarm is compared */
#define LPCR_LPWUI_EN BIT(3) /* and may wake the system */
#define LPSR_LPTA BIT(0)     /* the alarm went off; write 1 to clear */
#define LPPGDR_INIT 0x41736166

/* The counter runs at 32768 Hz: bits 46:15 are the seconds. */
#define SEC_SHIFT 15

struct rtc_mini {
	struct rtc_device *rtc;
	struct regmap *regmap;
	u32 offset;
};

/*
 * TODO(lab): the rtc_class_ops: read_time, set_time, read_alarm, set_alarm and
 * alarm_irq_enable, and the interrupt handler of the alarm.
 */

static int rtc_mini_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct rtc_mini *mini;

	mini = devm_kzalloc(dev, sizeof(*mini), GFP_KERNEL);
	if (!mini)
		return -ENOMEM;
	platform_set_drvdata(pdev, mini);

	/*
	 * TODO(lab): get the regmap and the offset from the node, initialise
	 * the glitch detector, clear the status, start the counter, request the
	 * interrupt and register an rtc_device that is able to wake the
	 * system (see the README).
	 */
	return 0;
}

static const struct of_device_id rtc_mini_of_match[] = {
	{ .compatible = "fsl,sec-v4.0-mon-rtc-lp" }, {}
};
MODULE_DEVICE_TABLE(of, rtc_mini_of_match);

static struct platform_driver rtc_mini_driver = {
	.probe = rtc_mini_probe,
	.driver = {
		.name = "rtc-mini",
		.of_match_table = rtc_mini_of_match,
	},
};
module_platform_driver(rtc_mini_driver);

MODULE_DESCRIPTION("i.MX SNVS low-power real-time counter");
MODULE_LICENSE("GPL");

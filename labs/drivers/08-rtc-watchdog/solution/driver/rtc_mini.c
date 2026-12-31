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

static u32 rtc_mini_read(struct rtc_mini *mini, unsigned int reg)
{
	u32 val = 0;

	regmap_read(mini->regmap, mini->offset + reg, &val);
	return val;
}

static void rtc_mini_write(struct rtc_mini *mini, unsigned int reg, u32 val)
{
	regmap_write(mini->regmap, mini->offset + reg, val);
}

static void rtc_mini_update(struct rtc_mini *mini, unsigned int reg, u32 mask,
			    u32 val)
{
	regmap_update_bits(mini->regmap, mini->offset + reg, mask, val);
}

static u64 rtc_mini_read_once(struct rtc_mini *mini)
{
	u64 high = rtc_mini_read(mini, LPSRTCMR);

	return high << 32 | rtc_mini_read(mini, LPSRTCLR);
}

/*
 * The counter changes while it is read, two registers at a time. Only two reads
 * in a row that agree can be trusted.
 */
static int rtc_mini_read_counter(struct rtc_mini *mini, u64 *counter)
{
	u64 last, now = rtc_mini_read_once(mini);
	int tries = 100;

	do {
		last = now;
		now = rtc_mini_read_once(mini);
		if (now == last) {
			*counter = now;
			return 0;
		}
	} while (--tries);

	return -ETIMEDOUT;
}

/*
 * A write to the low-power domain takes effect in its own slow clock domain:
 * wait for three of its cycles.
 */
static int rtc_mini_sync(struct rtc_mini *mini)
{
	u32 start = rtc_mini_read(mini, LPSRTCLR), now;

	return regmap_read_poll_timeout(mini->regmap, mini->offset + LPSRTCLR,
					now, now - start >= 3, 10, 10000);
}

static int rtc_mini_enable(struct rtc_mini *mini, bool enable)
{
	u32 lpcr;

	rtc_mini_update(mini, LPCR, LPCR_SRTC_ENV, enable ? LPCR_SRTC_ENV : 0);
	return regmap_read_poll_timeout(mini->regmap, mini->offset + LPCR, lpcr,
					!!(lpcr & LPCR_SRTC_ENV) == enable, 10,
					10000);
}

static int rtc_mini_read_time(struct device *dev, struct rtc_time *tm)
{
	struct rtc_mini *mini = dev_get_drvdata(dev);
	u64 counter;
	int ret;

	ret = rtc_mini_read_counter(mini, &counter);
	if (ret)
		return ret;

	rtc_time64_to_tm(counter >> SEC_SHIFT, tm);
	return 0;
}

static int rtc_mini_set_time(struct device *dev, struct rtc_time *tm)
{
	struct rtc_mini *mini = dev_get_drvdata(dev);
	u64 counter = (u64)rtc_tm_to_time64(tm) << SEC_SHIFT;
	int ret;

	/* The counter can be written only while it stands still. */
	ret = rtc_mini_enable(mini, false);
	if (ret)
		return ret;

	rtc_mini_write(mini, LPSRTCLR, lower_32_bits(counter));
	rtc_mini_write(mini, LPSRTCMR, upper_32_bits(counter));

	return rtc_mini_enable(mini, true);
}

static int rtc_mini_read_alarm(struct device *dev, struct rtc_wkalrm *alarm)
{
	struct rtc_mini *mini = dev_get_drvdata(dev);

	rtc_time64_to_tm(rtc_mini_read(mini, LPTAR), &alarm->time);
	alarm->enabled = !!(rtc_mini_read(mini, LPCR) & LPCR_LPTA_EN);
	alarm->pending = !!(rtc_mini_read(mini, LPSR) & LPSR_LPTA);
	return 0;
}

static int rtc_mini_alarm_irq_enable(struct device *dev, unsigned int enable)
{
	struct rtc_mini *mini = dev_get_drvdata(dev);
	u32 bits = LPCR_LPTA_EN | LPCR_LPWUI_EN;

	rtc_mini_update(mini, LPCR, bits, enable ? bits : 0);
	return rtc_mini_sync(mini);
}

static int rtc_mini_set_alarm(struct device *dev, struct rtc_wkalrm *alarm)
{
	struct rtc_mini *mini = dev_get_drvdata(dev);
	int ret;

	/* The old alarm must not go off while the new one is written. */
	ret = rtc_mini_alarm_irq_enable(dev, 0);
	if (ret)
		return ret;

	rtc_mini_write(mini, LPTAR, rtc_tm_to_time64(&alarm->time));
	rtc_mini_write(mini, LPSR, LPSR_LPTA);

	return rtc_mini_alarm_irq_enable(dev, alarm->enabled);
}

static const struct rtc_class_ops rtc_mini_ops = {
	.read_time = rtc_mini_read_time,
	.set_time = rtc_mini_set_time,
	.read_alarm = rtc_mini_read_alarm,
	.set_alarm = rtc_mini_set_alarm,
	.alarm_irq_enable = rtc_mini_alarm_irq_enable,
};

static irqreturn_t rtc_mini_irq(int irq, void *data)
{
	struct rtc_mini *mini = data;

	if (!(rtc_mini_read(mini, LPSR) & LPSR_LPTA))
		return IRQ_NONE;

	/* An alarm goes off once. No waiting here: this is hard IRQ context. */
	rtc_mini_update(mini, LPCR, LPCR_LPTA_EN | LPCR_LPWUI_EN, 0);
	rtc_mini_write(mini, LPSR, LPSR_LPTA);
	rtc_update_irq(mini->rtc, 1, RTC_IRQF | RTC_AF);
	return IRQ_HANDLED;
}

static void rtc_mini_no_wakeup(void *dev)
{
	device_init_wakeup(dev, false);
}

static int rtc_mini_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct rtc_mini *mini;
	int irq, ret;

	mini = devm_kzalloc(dev, sizeof(*mini), GFP_KERNEL);
	if (!mini)
		return -ENOMEM;
	platform_set_drvdata(pdev, mini);

	/* The registers belong to the SNVS node; other drivers share them. */
	mini->regmap = syscon_regmap_lookup_by_phandle(dev->of_node, "regmap");
	if (IS_ERR(mini->regmap))
		return PTR_ERR(mini->regmap);
	ret = of_property_read_u32(dev->of_node, "offset", &mini->offset);
	if (ret)
		return ret;

	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;

	/* Arm the glitch detector and forget old events. */
	rtc_mini_write(mini, LPPGDR, LPPGDR_INIT);
	rtc_mini_write(mini, LPSR, ~0U);
	ret = rtc_mini_enable(mini, true);
	if (ret)
		return ret;

	mini->rtc = devm_rtc_allocate_device(dev);
	if (IS_ERR(mini->rtc))
		return PTR_ERR(mini->rtc);
	mini->rtc->ops = &rtc_mini_ops;
	mini->rtc->range_max = U32_MAX;

	/*
	 * Able to wake the system, which makes "wakealarm" appear in sysfs, but
	 * not enabled to: the kernel's alarmtimer takes the first RTC that is
	 * enabled and never lets go of its module.
	 */
	device_set_wakeup_capable(dev, true);
	ret = devm_add_action_or_reset(dev, rtc_mini_no_wakeup, dev);
	if (ret)
		return ret;
	ret = devm_pm_set_wake_irq(dev, irq);
	if (ret)
		return ret;

	ret = devm_request_irq(dev, irq, rtc_mini_irq, IRQF_SHARED,
			       dev_name(dev), mini);
	if (ret)
		return ret;

	return devm_rtc_register_device(mini->rtc);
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

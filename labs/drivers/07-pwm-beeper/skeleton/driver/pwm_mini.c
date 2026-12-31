// SPDX-License-Identifier: GPL-2.0
/* The PWM of the i.MX6UL as a chip of the PWM framework */
#include <linux/bitfield.h>
#include <linux/bits.h>
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/math.h>
#include <linux/math64.h>
#include <linux/minmax.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/pwm.h>
#include <linux/time64.h>

#define PWMCR 0x00  /* control */
#define PWMSR 0x04  /* status */
#define PWMSAR 0x0c /* sample: the high time, in counts */
#define PWMPR 0x10  /* period, in counts, minus 2 */

#define PWMCR_STOPEN BIT(25) /* keep running in stop mode */
#define PWMCR_DOZEN BIT(24)  /* and in doze mode */
#define PWMCR_WAITEN BIT(23) /* and in wait mode */
#define PWMCR_DBGEN BIT(22)  /* and while the core is halted */
#define PWMCR_POUTC GENMASK(19, 18)
#define PWMCR_INVERTED 1
#define PWMCR_CLKSRC GENMASK(17, 16)
#define PWMCR_CLKSRC_HIGH 2	       /* the "per" clock */
#define PWMCR_PRESCALER GENMASK(15, 4) /* the divider minus 1 */
#define PWMCR_SWR BIT(3)	       /* software reset, clears itself */
#define PWMCR_EN BIT(0)

#define PWMSR_FIFOAV GENMASK(2, 0) /* samples waiting in the FIFO */

#define PWM_FIFO_WORDS 4
#define PRESCALER_MAX 0x1000
#define COUNTS_MAX 0x10000 /* PWMPR is at most 0xfffe */

enum { CLK_IPG, CLK_PER, CLK_COUNT };

struct pwm_mini {
	void __iomem *base;
	struct clk_bulk_data clks[CLK_COUNT];
	bool running; /* the output is on, and we hold the clocks for it */
};

static int pwm_mini_apply(struct pwm_chip *chip, struct pwm_device *pwm,
			  const struct pwm_state *state)
{
	/*
	 * TODO(lab): make the hardware do what *state says, or fail with
	 * -EINVAL if it cannot. The clocks are needed only while the output is
	 * enabled.
	 */
	return -EOPNOTSUPP;
}

/* TODO(lab): .get_state, which reads the state back from the registers */
static const struct pwm_ops pwm_mini_ops = {
	.apply = pwm_mini_apply,
};

static int pwm_mini_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct pwm_chip *chip;

	chip = devm_pwmchip_alloc(dev, 1, sizeof(struct pwm_mini));
	if (IS_ERR(chip))
		return PTR_ERR(chip);
	chip->ops = &pwm_mini_ops;

	/*
	 * TODO(lab): get the clocks "ipg" and "per" and map the registers.
	 * Make sure that nothing stays enabled after the module is removed.
	 */

	return devm_pwmchip_add(dev, chip);
}

static const struct of_device_id pwm_mini_of_match[] = {
	{ .compatible = "fsl,imx27-pwm" }, {}
};
MODULE_DEVICE_TABLE(of, pwm_mini_of_match);

static struct platform_driver pwm_mini_driver = {
	.probe = pwm_mini_probe,
	.driver = {
		.name = "pwm-mini",
		.of_match_table = pwm_mini_of_match,
	},
};
module_platform_driver(pwm_mini_driver);

MODULE_DESCRIPTION("i.MX6UL PWM");
MODULE_LICENSE("GPL");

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

static void pwm_mini_stop(struct pwm_mini *mini)
{
	if (!mini->running)
		return;

	writel(readl(mini->base + PWMCR) & ~PWMCR_EN, mini->base + PWMCR);
	clk_bulk_disable_unprepare(CLK_COUNT, mini->clks);
	mini->running = false;
}

/* Turn the clocks on and bring the registers and the FIFO to a known state. */
static int pwm_mini_start(struct pwm_mini *mini)
{
	u32 cr;
	int ret;

	ret = clk_bulk_prepare_enable(CLK_COUNT, mini->clks);
	if (ret)
		return ret;

	writel(PWMCR_SWR, mini->base + PWMCR);
	ret = readl_poll_timeout(mini->base + PWMCR, cr, !(cr & PWMCR_SWR), 100,
				 5000);
	if (ret) {
		clk_bulk_disable_unprepare(CLK_COUNT, mini->clks);
		return ret;
	}
	mini->running = true;
	return 0;
}

static int pwm_mini_apply(struct pwm_chip *chip, struct pwm_device *pwm,
			  const struct pwm_state *state)
{
	struct pwm_mini *mini = pwmchip_get_drvdata(chip);
	unsigned long rate = clk_get_rate(mini->clks[CLK_PER].clk);
	u32 cycles, duty, prescale, cr, sr;
	u64 wanted;
	int ret;

	/* The rest of the state means nothing while the output is off. */
	if (!state->enabled) {
		pwm_mini_stop(mini);
		return 0;
	}

	wanted = mul_u64_u64_div_u64(rate, state->period, NSEC_PER_SEC);
	if (wanted < 2 || wanted > (u64)PRESCALER_MAX * COUNTS_MAX)
		return -EINVAL;
	cycles = wanted;
	/* The smallest divider for which the counter is wide enough */
	prescale = DIV_ROUND_UP(cycles, COUNTS_MAX);
	duty = mul_u64_u64_div_u64(rate, state->duty_cycle, NSEC_PER_SEC);

	if (!mini->running) {
		ret = pwm_mini_start(mini);
		if (ret)
			return ret;
	} else {
		/*
		 * A write to a full FIFO is lost. One sample is used up per
		 * period, so give it two periods.
		 */
		ret = readl_poll_timeout(
			mini->base + PWMSR, sr,
			FIELD_GET(PWMSR_FIFOAV, sr) < PWM_FIFO_WORDS, 100,
			div_u64(pwm->state.period, 500) + 1000);
		if (ret)
			return ret;
	}

	cr = FIELD_PREP(PWMCR_PRESCALER, prescale - 1) |
	     FIELD_PREP(PWMCR_CLKSRC, PWMCR_CLKSRC_HIGH) | PWMCR_STOPEN |
	     PWMCR_DOZEN | PWMCR_WAITEN | PWMCR_DBGEN | PWMCR_EN;
	if (state->polarity == PWM_POLARITY_INVERSED)
		cr |= FIELD_PREP(PWMCR_POUTC, PWMCR_INVERTED);

	/* The sample register has 16 bits, one too few for 0x10000. */
	writel(min(duty / prescale, COUNTS_MAX - 1), mini->base + PWMSAR);
	writel(cycles / prescale - 2, mini->base + PWMPR);
	writel(cr, mini->base + PWMCR);
	return 0;
}

static int pwm_mini_get_state(struct pwm_chip *chip, struct pwm_device *pwm,
			      struct pwm_state *state)
{
	struct pwm_mini *mini = pwmchip_get_drvdata(chip);
	unsigned long rate;
	u32 cr, pr, sar, prescale;
	int ret;

	ret = clk_bulk_prepare_enable(CLK_COUNT, mini->clks);
	if (ret)
		return ret;
	rate = clk_get_rate(mini->clks[CLK_PER].clk);
	cr = readl(mini->base + PWMCR);
	pr = min(readl(mini->base + PWMPR), COUNTS_MAX - 2);
	sar = readl(mini->base + PWMSAR);
	clk_bulk_disable_unprepare(CLK_COUNT, mini->clks);

	prescale = FIELD_GET(PWMCR_PRESCALER, cr) + 1;
	state->enabled = cr & PWMCR_EN;
	state->polarity = FIELD_GET(PWMCR_POUTC, cr) == PWMCR_INVERTED
				  ? PWM_POLARITY_INVERSED
				  : PWM_POLARITY_NORMAL;
	/* Rounded up, so that applying this state writes the same registers */
	state->period =
		DIV_ROUND_UP_ULL((u64)(pr + 2) * prescale * NSEC_PER_SEC, rate);
	/* The sample register reads as written only while the PWM runs. */
	state->duty_cycle = 0;
	if (state->enabled)
		state->duty_cycle = DIV_ROUND_UP_ULL(
			(u64)min(sar, pr + 2) * prescale * NSEC_PER_SEC, rate);
	return 0;
}

static const struct pwm_ops pwm_mini_ops = {
	.apply = pwm_mini_apply,
	.get_state = pwm_mini_get_state,
};

static void pwm_mini_release(void *data)
{
	pwm_mini_stop(data);
}

static int pwm_mini_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct pwm_chip *chip;
	struct pwm_mini *mini;
	int ret;

	chip = devm_pwmchip_alloc(dev, 1, sizeof(*mini));
	if (IS_ERR(chip))
		return PTR_ERR(chip);
	mini = pwmchip_get_drvdata(chip);
	chip->ops = &pwm_mini_ops;

	mini->clks[CLK_IPG].id = "ipg";
	mini->clks[CLK_PER].id = "per";
	ret = devm_clk_bulk_get(dev, CLK_COUNT, mini->clks);
	if (ret)
		return dev_err_probe(dev, ret, "no clocks\n");

	mini->base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(mini->base))
		return PTR_ERR(mini->base);

	/* If the boot loader left the PWM running, its clocks must stay on. */
	ret = clk_bulk_prepare_enable(CLK_COUNT, mini->clks);
	if (ret)
		return ret;
	mini->running = readl(mini->base + PWMCR) & PWMCR_EN;
	if (!mini->running)
		clk_bulk_disable_unprepare(CLK_COUNT, mini->clks);

	/* Registered before the chip, so it runs after the chip is gone */
	ret = devm_add_action_or_reset(dev, pwm_mini_release, mini);
	if (ret)
		return ret;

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

// SPDX-License-Identifier: GPL-2.0
/* ADC1 of the i.MX6ULL as an IIO device: single software-triggered conversions
 */
#include <linux/bitops.h>
#include <linux/cleanup.h>
#include <linux/clk.h>
#include <linux/completion.h>
#include <linux/iio/buffer.h>
#include <linux/iio/iio.h>
#include <linux/iio/trigger_consumer.h>
#include <linux/iio/triggered_buffer.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/math64.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>

#define ADC_HC0 0x00 /* control: interrupt enable and channel */
#define ADC_HS 0x08  /* status */
#define ADC_R0 0x0c  /* result */
#define ADC_CFG 0x14 /* configuration */
#define ADC_GC 0x18  /* general control */
#define ADC_GS 0x1c  /* general status */

#define ADC_HC0_AIEN BIT(7)
#define ADC_HC0_ADCH_OFF 0x1f /* no channel: conversions disabled */
#define ADC_HS_COCO0 BIT(0)
#define ADC_R0_DATA GENMASK(11, 0)

#define ADC_CFG_MODE_12BIT (2 << 2)
#define ADC_CFG_ADLSMP BIT(4)	  /* long sample time */
#define ADC_CFG_ADIV_8 (3 << 5)	  /* ADCK is the IPG clock / 8 */
#define ADC_CFG_ADSTS_24 (3 << 8) /* 24 ADCK cycles of sampling */
#define ADC_CFG_OVWREN BIT(16)	  /* a new result replaces an unread one */
#define ADC_GC_CAL BIT(7)
#define ADC_GS_CALF BIT(1)

#define ADC_NUM_INPUTS 10
/*
 * The channel number mainline vf610_adc.c uses for the temperature sensor. The
 * i.MX6ULL reference manual calls it reserved.
 */
#define ADC_CHANNEL_TEMP 26
/* The sensor's typical values from mainline: 699 mV at 25 C, -1.84 mV per K */
#define ADC_TEMP_UV_AT_25C 699000
#define ADC_TEMP_UV_PER_K 1840

#define ADC_TIMEOUT msecs_to_jiffies(100)

struct adc_mini {
	void __iomem *regs;
	int irq;
	int vref_uv;
	/* One conversion at a time: HC0, value and done belong together */
	struct mutex lock;
	struct completion done;
	u16 value;
	/* What one trigger pushes into the buffer */
	struct {
		u16 channels[ADC_NUM_INPUTS];
		aligned_s64 timestamp;
	} scan;
};

#define ADC_MINI_VOLTAGE(n)                                                    \
	{					\
	.type = IIO_VOLTAGE,					\
	.indexed = 1,						\
	.channel = (n),						\
	.info_mask_separate = BIT(IIO_CHAN_INFO_RAW),		\
	.info_mask_shared_by_type = BIT(IIO_CHAN_INFO_SCALE),	\
	.scan_index = (n),					\
	.scan_type = {						\
		.sign = 'u',					\
		.realbits = 12,					\
		.storagebits = 16,				\
		.endianness = IIO_CPU,				\
	},							\
}

static const struct iio_chan_spec adc_mini_channels[] = {
	ADC_MINI_VOLTAGE(0),
	ADC_MINI_VOLTAGE(1),
	ADC_MINI_VOLTAGE(2),
	ADC_MINI_VOLTAGE(3),
	ADC_MINI_VOLTAGE(4),
	ADC_MINI_VOLTAGE(5),
	ADC_MINI_VOLTAGE(6),
	ADC_MINI_VOLTAGE(7),
	ADC_MINI_VOLTAGE(8),
	ADC_MINI_VOLTAGE(9),
	{
		.type = IIO_TEMP,
		.channel = ADC_CHANNEL_TEMP,
		.info_mask_separate = BIT(IIO_CHAN_INFO_PROCESSED),
		.scan_index = -1, /* not in the buffer */
	},
	IIO_CHAN_SOFT_TIMESTAMP(ADC_NUM_INPUTS),
};

static irqreturn_t adc_mini_irq(int irq, void *data)
{
	struct adc_mini *adc = data;

	if (!(readl(adc->regs + ADC_HS) & ADC_HS_COCO0))
		return IRQ_NONE;

	/* Reading the result clears COCO0 and with it the interrupt. */
	adc->value = readl(adc->regs + ADC_R0) & ADC_R0_DATA;
	complete(&adc->done);
	return IRQ_HANDLED;
}

/* Wait for the interrupt that ends a conversion or the calibration. */
static int adc_mini_wait(struct adc_mini *adc)
{
	if (wait_for_completion_timeout(&adc->done, ADC_TIMEOUT))
		return 0;

	/* Give up: stop the hardware and let a late handler finish. */
	writel(ADC_HC0_ADCH_OFF, adc->regs + ADC_HC0);
	synchronize_irq(adc->irq);
	return -ETIMEDOUT;
}

static int adc_mini_convert(struct adc_mini *adc, unsigned int channel,
			    u16 *value)
{
	int ret;

	guard(mutex)(&adc->lock);
	reinit_completion(&adc->done);
	/* With the software trigger, this write starts the conversion. */
	writel(ADC_HC0_AIEN | channel, adc->regs + ADC_HC0);
	ret = adc_mini_wait(adc);
	if (ret)
		return ret;

	*value = adc->value;
	return 0;
}

static int adc_mini_calibrate(struct adc_mini *adc)
{
	int ret;

	/* The configuration must be final; calibration depends on it. */
	writel(ADC_CFG_MODE_12BIT | ADC_CFG_ADIV_8 | ADC_CFG_ADLSMP |
		       ADC_CFG_ADSTS_24 | ADC_CFG_OVWREN,
	       adc->regs + ADC_CFG);
	writel(ADC_GS_CALF, adc->regs + ADC_GS); /* write 1 to clear */

	reinit_completion(&adc->done);
	writel(ADC_HC0_AIEN | ADC_HC0_ADCH_OFF, adc->regs + ADC_HC0);
	writel(ADC_GC_CAL, adc->regs + ADC_GC);
	/* No register may be written until the calibration has ended. */
	ret = adc_mini_wait(adc);
	if (ret)
		return ret;

	if (readl(adc->regs + ADC_GS) & ADC_GS_CALF)
		return -EIO;
	return 0;
}

static int adc_mini_read_raw(struct iio_dev *indio_dev,
			     const struct iio_chan_spec *chan, int *val,
			     int *val2, long mask)
{
	struct adc_mini *adc = iio_priv(indio_dev);
	u16 sample;
	s64 uv;
	int ret;

	switch (mask) {
	case IIO_CHAN_INFO_RAW:
	case IIO_CHAN_INFO_PROCESSED:
		/* While the buffer runs, the converter belongs to the trigger.
		 */
		if (!iio_device_claim_direct(indio_dev))
			return -EBUSY;
		ret = adc_mini_convert(adc, chan->channel, &sample);
		iio_device_release_direct(indio_dev);
		if (ret)
			return ret;

		if (mask == IIO_CHAN_INFO_RAW) {
			*val = sample;
		} else {
			/* millidegrees: the voltage falls as it gets warmer */
			uv = mul_u32_u32(sample, adc->vref_uv) >> 12;
			*val = 25000 - div_s64((uv - ADC_TEMP_UV_AT_25C) * 1000,
					       ADC_TEMP_UV_PER_K);
		}
		return IIO_VAL_INT;

	case IIO_CHAN_INFO_SCALE:
		/* millivolts per step: vref / 2^12 */
		*val = adc->vref_uv / 1000;
		*val2 = 12;
		return IIO_VAL_FRACTIONAL_LOG2;

	default:
		return -EINVAL;
	}
}

static const struct iio_info adc_mini_info = {
	.read_raw = adc_mini_read_raw,
};

/* The thread of the trigger: convert the enabled channels one after another. */
static irqreturn_t adc_mini_scan(int irq, void *data)
{
	struct iio_poll_func *pf = data;
	struct iio_dev *indio_dev = pf->indio_dev;
	struct adc_mini *adc = iio_priv(indio_dev);
	unsigned int channel, i = 0;
	int ret;

	/* The scan index of a voltage channel is its number. */
	for (channel = 0; channel < ADC_NUM_INPUTS; channel++) {
		if (!test_bit(channel, indio_dev->active_scan_mask))
			continue;
		ret = adc_mini_convert(adc, channel, &adc->scan.channels[i++]);
		if (ret) {
			dev_err_ratelimited(&indio_dev->dev, "channel %u: %d\n",
					    channel, ret);
			goto done;
		}
	}
	iio_push_to_buffers_with_ts(indio_dev, &adc->scan, sizeof(adc->scan),
				    pf->timestamp);
done:
	iio_trigger_notify_done(indio_dev->trig);
	return IRQ_HANDLED;
}

static int adc_mini_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct iio_dev *indio_dev;
	struct adc_mini *adc;
	struct clk *clk;
	int ret;

	indio_dev = devm_iio_device_alloc(dev, sizeof(*adc));
	if (!indio_dev)
		return -ENOMEM;
	adc = iio_priv(indio_dev);
	init_completion(&adc->done);
	ret = devm_mutex_init(dev, &adc->lock);
	if (ret)
		return ret;

	adc->regs = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(adc->regs))
		return PTR_ERR(adc->regs);

	clk = devm_clk_get_enabled(dev, "adc");
	if (IS_ERR(clk))
		return dev_err_probe(dev, PTR_ERR(clk), "no clock\n");

	adc->vref_uv = devm_regulator_get_enable_read_voltage(dev, "vref");
	if (adc->vref_uv < 0)
		return dev_err_probe(dev, adc->vref_uv,
				     "no reference voltage\n");

	adc->irq = platform_get_irq(pdev, 0);
	if (adc->irq < 0)
		return adc->irq;
	ret = devm_request_irq(dev, adc->irq, adc_mini_irq, 0, dev_name(dev),
			       adc);
	if (ret)
		return ret;

	ret = adc_mini_calibrate(adc);
	if (ret)
		return dev_err_probe(dev, ret, "calibration failed\n");

	indio_dev->name = "adc_mini";
	indio_dev->info = &adc_mini_info;
	indio_dev->modes = INDIO_DIRECT_MODE;
	indio_dev->channels = adc_mini_channels;
	indio_dev->num_channels = ARRAY_SIZE(adc_mini_channels);

	/* The top half stores the time, the thread converts and may sleep. */
	ret = devm_iio_triggered_buffer_setup(
		dev, indio_dev, iio_pollfunc_store_time, adc_mini_scan, NULL);
	if (ret)
		return ret;

	return devm_iio_device_register(dev, indio_dev);
}

static const struct of_device_id adc_mini_of_match[] = {
	{ .compatible = "fsl,vf610-adc" }, {}
};
MODULE_DEVICE_TABLE(of, adc_mini_of_match);

static struct platform_driver adc_mini_driver = {
	.driver = {
		.name = "adc_mini",
		.of_match_table = adc_mini_of_match,
	},
	.probe = adc_mini_probe,
};
module_platform_driver(adc_mini_driver);

MODULE_DESCRIPTION("i.MX6ULL ADC");
MODULE_LICENSE("GPL");

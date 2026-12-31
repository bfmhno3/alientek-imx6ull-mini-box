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

/*
 * TODO(lab): the channels: voltage 0 to 9 with raw and a common scale, the
 * temperature with a processed value in millidegrees, and the timestamp.
 *
 * TODO(lab): the interrupt handler, one conversion with a timeout, and the
 * calibration.
 */

static int adc_mini_read_raw(struct iio_dev *indio_dev,
			     const struct iio_chan_spec *chan, int *val,
			     int *val2, long mask)
{
	/*
	 * TODO(lab): raw, processed and scale. A conversion must not disturb a
	 * running buffer.
	 */
	return -EINVAL;
}

static const struct iio_info adc_mini_info = {
	.read_raw = adc_mini_read_raw,
};

/* TODO(lab): the thread of the trigger, which fills scan and pushes it. */

static int adc_mini_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct iio_dev *indio_dev;
	struct adc_mini *adc;

	indio_dev = devm_iio_device_alloc(dev, sizeof(*adc));
	if (!indio_dev)
		return -ENOMEM;
	adc = iio_priv(indio_dev);

	adc->regs = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(adc->regs))
		return PTR_ERR(adc->regs);

	/*
	 * TODO(lab): the clock, the reference voltage, the interrupt, the
	 * calibration, the channels and the triggered buffer.
	 */

	indio_dev->name = "adc_mini";
	indio_dev->info = &adc_mini_info;
	indio_dev->modes = INDIO_DIRECT_MODE;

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

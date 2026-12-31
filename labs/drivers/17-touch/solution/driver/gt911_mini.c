// SPDX-License-Identifier: GPL-2.0
/* A Goodix GT911 touch controller as a multitouch input device */
#include <linux/bitfield.h>
#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/input/touchscreen.h>
#include <linux/interrupt.h>
#include <linux/iopoll.h>
#include <linux/irq.h>
#include <linux/module.h>
#include <linux/regmap.h>
#include <linux/unaligned.h>

/* The registers have 16-bit addresses; multi-byte values are little-endian. */
#define GT911_REG_CONFIG 0x8047 /* the configuration starts here */
#define GT911_REG_ID 0x8140	/* "911" and a NUL */
#define GT911_REG_STATUS 0x814e
#define GT911_REG_POINTS 0x814f

/* Offsets into the configuration */
#define GT911_CFG_X_MAX 1   /* 16 bits: width in pixels */
#define GT911_CFG_Y_MAX 3   /* 16 bits: height in pixels */
#define GT911_CFG_SWITCH1 6 /* bits 1:0: interrupt trigger */
#define GT911_CFG_LEN 7	    /* as far as this driver reads */
#define GT911_CFG_TRIGGER GENMASK(1, 0)

#define GT911_STATUS_READY BIT(7) /* the points are valid */
#define GT911_STATUS_COUNT GENMASK(3, 0)

#define GT911_MAX_CONTACTS 5
/* One point: track id, x, y, size (16 bits each), one reserved byte */
#define GT911_POINT_SIZE 8

/* The address that the interrupt line selects when it is high during reset */
#define GT911_ADDR_INT_HIGH 0x14

struct gt911 {
	struct regmap *regmap;
	struct input_dev *input;
	struct touchscreen_properties prop;
};

static const struct regmap_config gt911_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
};

/*
 * Reset the chip. It samples the interrupt line when the reset is released to
 * choose its I2C address: low selects 0x5d, high selects 0x14. The times are
 * those of drivers/input/touchscreen/goodix.c.
 */
static int gt911_reset(struct i2c_client *client, struct gpio_desc *reset,
		       struct gpio_desc *irq)
{
	int ret;

	/* The reset line is already an output and low. */
	msleep(20);
	ret = gpiod_direction_output(irq, client->addr == GT911_ADDR_INT_HIGH);
	if (ret)
		return ret;
	usleep_range(100, 2000);
	ret = gpiod_direction_output(reset, 1);
	if (ret)
		return ret;
	usleep_range(6000, 10000);

	/* Hold the line low while the firmware starts, then let go of it. */
	ret = gpiod_direction_output(irq, 0);
	if (ret)
		return ret;
	msleep(50);
	return gpiod_direction_input(irq);
}

static int gt911_report_frame(struct gt911 *ts)
{
	u8 points[GT911_MAX_CONTACTS * GT911_POINT_SIZE];
	struct input_dev *input = ts->input;
	unsigned int status, count, i;
	int ret, err;

	/* The interrupt may come a little before the data is complete. */
	ret = read_poll_timeout(
		regmap_read, err, err || (status & GT911_STATUS_READY), 1000,
		20000, false, ts->regmap, GT911_REG_STATUS, &status);
	if (ret)
		return ret;
	if (err)
		return err;

	count = FIELD_GET(GT911_STATUS_COUNT, status);
	if (count > GT911_MAX_CONTACTS)
		return -EPROTO;
	if (count) {
		ret = regmap_bulk_read(ts->regmap, GT911_REG_POINTS, points,
				       count * GT911_POINT_SIZE);
		if (ret)
			return ret;
	}

	for (i = 0; i < count; i++) {
		const u8 *point = &points[i * GT911_POINT_SIZE];
		/* The position in the buffer says nothing; the id does. */
		int slot = input_mt_get_slot_by_key(input, point[0]);

		if (slot < 0)
			continue;
		input_mt_slot(input, slot);
		input_mt_report_slot_state(input, MT_TOOL_FINGER, true);
		touchscreen_report_pos(input, &ts->prop,
				       get_unaligned_le16(&point[1]),
				       get_unaligned_le16(&point[3]), true);
		input_report_abs(input, ABS_MT_TOUCH_MAJOR,
				 get_unaligned_le16(&point[5]));
	}
	/* Releases the slots that this frame did not mention. */
	input_mt_sync_frame(input);
	input_sync(input);
	return 0;
}

static irqreturn_t gt911_thread(int irq, void *data)
{
	struct gt911 *ts = data;
	int ret;

	ret = gt911_report_frame(ts);
	/* -ETIMEDOUT: the line moved, but there is no data. */
	if (ret && ret != -ETIMEDOUT)
		dev_err_ratelimited(ts->input->dev.parent,
				    "cannot read the touches: %d\n", ret);

	/* Always: the chip does not fill the buffer again until this. */
	ret = regmap_write(ts->regmap, GT911_REG_STATUS, 0);
	if (ret)
		dev_err_ratelimited(ts->input->dev.parent,
				    "cannot clear the status: %d\n", ret);
	return IRQ_HANDLED;
}

static int gt911_probe(struct i2c_client *client)
{
	/* Indexed by the two trigger bits of the configuration */
	static const unsigned long triggers[] = {
		IRQ_TYPE_EDGE_RISING,
		IRQ_TYPE_EDGE_FALLING,
		IRQ_TYPE_LEVEL_LOW,
		IRQ_TYPE_LEVEL_HIGH,
	};
	struct device *dev = &client->dev;
	struct gpio_desc *reset, *irq;
	u8 id[4], config[GT911_CFG_LEN];
	unsigned int width, height;
	struct input_dev *input;
	struct gt911 *ts;
	int ret;

	if (!client->irq)
		return dev_err_probe(dev, -EINVAL, "no interrupt\n");

	ts = devm_kzalloc(dev, sizeof(*ts), GFP_KERNEL);
	if (!ts)
		return -ENOMEM;

	ts->regmap = devm_regmap_init_i2c(client, &gt911_regmap_config);
	if (IS_ERR(ts->regmap))
		return PTR_ERR(ts->regmap);

	irq = devm_gpiod_get(dev, "irq", GPIOD_IN);
	if (IS_ERR(irq))
		return dev_err_probe(dev, PTR_ERR(irq), "no irq-gpios\n");
	/* The binding flags both lines active high: values are pin levels. */
	reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(reset))
		return dev_err_probe(dev, PTR_ERR(reset), "no reset-gpios\n");

	ret = gt911_reset(client, reset, irq);
	if (ret)
		return dev_err_probe(dev, ret, "cannot reset the chip\n");

	ret = regmap_bulk_read(ts->regmap, GT911_REG_ID, id, sizeof(id));
	if (ret)
		return dev_err_probe(dev, ret, "no answer\n");
	if (memcmp(id, "911", sizeof(id)))
		return dev_err_probe(dev, -ENODEV, "not a GT911: id %*ph\n",
				     (int)sizeof(id), id);

	ret = regmap_bulk_read(ts->regmap, GT911_REG_CONFIG, config,
			       sizeof(config));
	if (ret)
		return dev_err_probe(dev, ret,
				     "cannot read the configuration\n");
	width = get_unaligned_le16(&config[GT911_CFG_X_MAX]);
	height = get_unaligned_le16(&config[GT911_CFG_Y_MAX]);
	if (!width || !height)
		return dev_err_probe(dev, -EINVAL,
				     "no resolution configured\n");

	input = devm_input_allocate_device(dev);
	if (!input)
		return -ENOMEM;
	ts->input = input;
	input->name = "gt911-mini";
	input->id.bustype = BUS_I2C;
	input_set_abs_params(input, ABS_MT_POSITION_X, 0, width - 1, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_Y, 0, height - 1, 0, 0);
	input_set_abs_params(input, ABS_MT_TOUCH_MAJOR, 0, 255, 0, 0);
	/* The device tree may resize, mirror or rotate the axes. */
	touchscreen_parse_properties(input, true, &ts->prop);

	ret = input_mt_init_slots(input, GT911_MAX_CONTACTS,
				  INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
	if (ret)
		return ret;
	ret = input_register_device(input);
	if (ret)
		return ret;

	/* After the registration: devm frees the interrupt first. */
	return devm_request_threaded_irq(
		dev, client->irq, NULL, gt911_thread,
		triggers[FIELD_GET(GT911_CFG_TRIGGER,
				   config[GT911_CFG_SWITCH1])] |
			IRQF_ONESHOT,
		"gt911-mini", ts);
}

static const struct of_device_id gt911_of_match[] = {
	{ .compatible = "goodix,gt911" }, {}
};
MODULE_DEVICE_TABLE(of, gt911_of_match);

static struct i2c_driver gt911_driver = {
	.driver = {
		.name = "gt911_mini",
		.of_match_table = gt911_of_match,
	},
	.probe = gt911_probe,
};
module_i2c_driver(gt911_driver);

MODULE_DESCRIPTION("Goodix GT911 touch controller");
MODULE_LICENSE("GPL");

// SPDX-License-Identifier: GPL-2.0
/* A Modbus RTU thermometer on a serial port, as a hwmon device */

#include <linux/completion.h>
#include <linux/crc16.h>
#include <linux/hwmon.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/property.h>
#include <linux/serdev.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/unaligned.h>

/* Function code "read holding registers"; the top bit marks an exception. */
#define MODBUS_READ_HOLDING 0x03
#define MODBUS_EXCEPTION 0x80

/* Address, function, first register, register count, CRC */
#define MODBUS_REQUEST_LEN 8
/* Address, function, byte count, one register, CRC */
#define MODBUS_REPLY_LEN 7
/* Address, function, exception code, CRC */
#define MODBUS_EXCEPTION_LEN 5

#define MODBUS_TIMEOUT msecs_to_jiffies(200)
#define MODBUS_ATTEMPTS 2 /* the request and one retry */

struct modbus_temp {
	struct serdev_device *serdev;
	u8 address;
	/* One transaction on the line at a time */
	struct mutex lock;
	/* Protects what receive_buf shares with the transaction */
	spinlock_t rx_lock;
	u8 rx[MODBUS_REPLY_LEN];
	size_t rx_len;
	bool waiting; /* for a reply; everything else is dropped */
	int error;    /* of the reply */
	s16 value;    /* tenths of a degree */
	struct completion done;
};

/*
 * The length of the reply that starts with these bytes, as far as they tell:
 * more than @have means "wait", 0 means that no reply starts here.
 */
static size_t modbus_temp_reply_len(const u8 *buf, size_t have, u8 address)
{
	if (buf[0] != address)
		return 0;
	if (have < 2)
		return 2;
	if (buf[1] == (MODBUS_READ_HOLDING | MODBUS_EXCEPTION))
		return MODBUS_EXCEPTION_LEN;
	if (buf[1] != MODBUS_READ_HOLDING)
		return 0;
	if (have < 3)
		return 3;
	/* One register has two bytes. */
	return buf[2] == 2 ? MODBUS_REPLY_LEN : 0;
}

/* Called with rx_lock held after each byte that was added to rx. */
static void modbus_temp_parse(struct modbus_temp *mt)
{
	size_t len;

	while (mt->rx_len) {
		len = modbus_temp_reply_len(mt->rx, mt->rx_len, mt->address);
		if (!len) {
			/* Noise: look for a reply one byte later. */
			memmove(mt->rx, mt->rx + 1, --mt->rx_len);
			continue;
		}
		if (mt->rx_len < len)
			return;

		/* The CRC of a frame including its own CRC is 0. */
		if (crc16(0xffff, mt->rx, len)) {
			mt->error = -EBADMSG;
		} else if (mt->rx[1] & MODBUS_EXCEPTION) {
			mt->error = -EIO;
		} else {
			mt->error = 0;
			mt->value = get_unaligned_be16(&mt->rx[3]);
		}
		mt->waiting = false;
		complete(&mt->done);
		return;
	}
}

/* The bytes arrive as the UART hands them over, in pieces of any size. */
static size_t modbus_temp_receive(struct serdev_device *serdev, const u8 *buf,
				  size_t count)
{
	struct modbus_temp *mt = serdev_device_get_drvdata(serdev);
	size_t i;

	spin_lock(&mt->rx_lock);
	for (i = 0; i < count && mt->waiting; i++) {
		mt->rx[mt->rx_len++] = buf[i];
		modbus_temp_parse(mt);
	}
	spin_unlock(&mt->rx_lock);

	/* All consumed: what is not part of a reply is of no use later. */
	return count;
}

static const struct serdev_device_ops modbus_temp_serdev_ops = {
	.receive_buf = modbus_temp_receive,
	.write_wakeup = serdev_device_write_wakeup,
};

/* Send the request once and wait for the reply. */
static int modbus_temp_exchange(struct modbus_temp *mt, const u8 *request,
				s16 *value)
{
	ssize_t written;
	int ret;

	/* Before the request: the reply can come before the write returns. */
	scoped_guard(spinlock, &mt->rx_lock)
	{
		reinit_completion(&mt->done);
		mt->rx_len = 0;
		mt->waiting = true;
	}

	written = serdev_device_write(mt->serdev, request, MODBUS_REQUEST_LEN,
				      MODBUS_TIMEOUT);
	if (written != MODBUS_REQUEST_LEN)
		return written < 0 ? written : -EIO;

	wait_for_completion_timeout(&mt->done, MODBUS_TIMEOUT);

	/* The completion may have timed out just as the reply arrived. */
	spin_lock(&mt->rx_lock);
	ret = mt->waiting ? -ETIMEDOUT : mt->error;
	mt->waiting = false;
	*value = mt->value;
	spin_unlock(&mt->rx_lock);
	return ret;
}

static int modbus_temp_read_register(struct modbus_temp *mt, s16 *value)
{
	/* Register 0, one register */
	u8 request[MODBUS_REQUEST_LEN] = { mt->address, MODBUS_READ_HOLDING,
					   0,		0,
					   0,		1 };
	int attempt, ret;

	/* Unlike everything else in the frame, the CRC is little-endian. */
	put_unaligned_le16(crc16(0xffff, request, 6), &request[6]);

	guard(mutex)(&mt->lock);
	for (attempt = 0; attempt < MODBUS_ATTEMPTS; attempt++) {
		ret = modbus_temp_exchange(mt, request, value);
		/*
		 * A lost or damaged frame may be fine the next time. An
		 * exception is the slave's answer: asking again changes
		 * nothing.
		 */
		if (ret != -ETIMEDOUT && ret != -EBADMSG)
			break;
	}
	return ret;
}

static umode_t modbus_temp_is_visible(const void *data,
				      enum hwmon_sensor_types type, u32 attr,
				      int channel)
{
	return 0444;
}

static int modbus_temp_read(struct device *dev, enum hwmon_sensor_types type,
			    u32 attr, int channel, long *val)
{
	struct modbus_temp *mt = dev_get_drvdata(dev);
	s16 tenths;
	int ret;

	ret = modbus_temp_read_register(mt, &tenths);
	if (ret)
		return ret;

	*val = tenths * 100; /* millidegrees */
	return 0;
}

static const struct hwmon_channel_info *const modbus_temp_channels[] = {
	HWMON_CHANNEL_INFO(temp, HWMON_T_INPUT), NULL
};

static const struct hwmon_ops modbus_temp_hwmon_ops = {
	.is_visible = modbus_temp_is_visible,
	.read = modbus_temp_read,
};

static const struct hwmon_chip_info modbus_temp_chip_info = {
	.ops = &modbus_temp_hwmon_ops,
	.info = modbus_temp_channels,
};

static int modbus_temp_probe(struct serdev_device *serdev)
{
	struct device *dev = &serdev->dev;
	struct modbus_temp *mt;
	struct device *hwmon;
	u32 address, speed = 9600;
	int ret;

	ret = device_property_read_u32(dev, "alientek,address", &address);
	if (ret)
		return dev_err_probe(dev, ret, "no alientek,address\n");
	/* 0 is the broadcast address, 248 to 255 are reserved. */
	if (address < 1 || address > 247)
		return dev_err_probe(dev, -EINVAL, "bad slave address %u\n",
				     address);
	device_property_read_u32(dev, "current-speed", &speed);

	mt = devm_kzalloc(dev, sizeof(*mt), GFP_KERNEL);
	if (!mt)
		return -ENOMEM;
	mt->serdev = serdev;
	mt->address = address;
	ret = devm_mutex_init(dev, &mt->lock);
	if (ret)
		return ret;
	spin_lock_init(&mt->rx_lock);
	init_completion(&mt->done);

	/* Everything the callbacks use is ready before the port opens. */
	serdev_device_set_drvdata(serdev, mt);
	serdev_device_set_client_ops(serdev, &modbus_temp_serdev_ops);
	ret = devm_serdev_device_open(dev, serdev);
	if (ret)
		return dev_err_probe(dev, ret, "cannot open the port\n");

	serdev_device_set_baudrate(serdev, speed);
	serdev_device_set_flow_control(serdev, false);
	ret = serdev_device_set_parity(serdev, SERDEV_PARITY_NONE);
	if (ret)
		return ret;

	/* devm undoes in reverse order: hwmon goes before the port closes. */
	hwmon = devm_hwmon_device_register_with_info(
		dev, "modbus_temp", mt, &modbus_temp_chip_info, NULL);
	return PTR_ERR_OR_ZERO(hwmon);
}

static const struct of_device_id modbus_temp_of_match[] = {
	{ .compatible = "alientek,modbus-thermometer" }, {}
};
MODULE_DEVICE_TABLE(of, modbus_temp_of_match);

static struct serdev_device_driver modbus_temp_driver = {
	.driver = {
		.name = "modbus_temp",
		.of_match_table = modbus_temp_of_match,
	},
	.probe = modbus_temp_probe,
};
module_serdev_device_driver(modbus_temp_driver);

MODULE_DESCRIPTION("Modbus RTU thermometer");
MODULE_LICENSE("GPL");

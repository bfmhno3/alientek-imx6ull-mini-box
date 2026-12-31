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

static int modbus_temp_probe(struct serdev_device *serdev)
{
	struct device *dev = &serdev->dev;
	struct modbus_temp *mt;

	mt = devm_kzalloc(dev, sizeof(*mt), GFP_KERNEL);
	if (!mt)
		return -ENOMEM;
	mt->serdev = serdev;

	/*
	 * TODO(lab):
	 * - read "alientek,address" (1 to 247) and "current-speed";
	 * - set the client operations, open the port, set the baud rate, no
	 *   flow control, no parity;
	 * - register a hwmon device "modbus_temp" with temp1_input.
	 * A read sends one request (function 3, register 0, one register,
	 * CRC low byte first) and waits 200 ms for the reply, which
	 * receive_buf puts together from the pieces it is given. After a
	 * timeout or a bad CRC, try once more. Errors: -ETIMEDOUT, -EBADMSG,
	 * and -EIO for an exception reply.
	 */

	return 0;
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

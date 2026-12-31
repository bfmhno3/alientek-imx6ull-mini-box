// SPDX-License-Identifier: GPL-2.0
/* An SPI EEPROM of the AT25 family with 16-bit addresses, as an nvmem device */

#include <linux/iopoll.h>
#include <linux/log2.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/nvmem-provider.h>
#include <linux/property.h>
#include <linux/spi/spi.h>

/* Instructions */
#define EEPROM_WRITE 0x02
#define EEPROM_READ 0x03
#define EEPROM_RDSR 0x05 /* read the status register */
#define EEPROM_WREN 0x06 /* set the write enable latch */

#define EEPROM_SR_BUSY BIT(0) /* a write cycle is in progress */

/* The instruction byte and the two address bytes */
#define EEPROM_HEADER 3
/* A write cycle takes a few milliseconds; give up well after that. */
#define EEPROM_TIMEOUT_US (25 * USEC_PER_MSEC)

struct eeprom_mini {
	struct spi_device *spi;
	struct mutex lock; /* what does it have to cover? */
	u32 size;
	u32 page_size;
};

static int eeprom_mini_probe(struct spi_device *spi)
{
	struct device *dev = &spi->dev;
	struct eeprom_mini *ee;
	int ret;

	ee = devm_kzalloc(dev, sizeof(*ee), GFP_KERNEL);
	if (!ee)
		return -ENOMEM;
	ee->spi = spi;
	ret = devm_mutex_init(dev, &ee->lock);
	if (ret)
		return ret;

	/*
	 * TODO(lab):
	 * - read "size", "pagesize" and "address-width" and refuse what the
	 *   driver cannot handle;
	 * - wait until the status register says ready;
	 * - register an nvmem device named "mini-eeprom" (no number behind it)
	 *   with a reg_read and a reg_write of your own.
	 * Reading: READ, the address high byte first, then the data.
	 * Writing: page by page; each page needs WREN, then WRITE with the
	 * address and the data, then polling until the chip is ready.
	 */

	return 0;
}

static const struct of_device_id eeprom_mini_of_match[] = {
	{ .compatible = "atmel,at25" }, {}
};
MODULE_DEVICE_TABLE(of, eeprom_mini_of_match);

/* The SPI core builds the module alias from the compatible without the vendor.
 */
static const struct spi_device_id eeprom_mini_id[] = { { "at25" }, {} };
MODULE_DEVICE_TABLE(spi, eeprom_mini_id);

static struct spi_driver eeprom_mini_driver = {
	.driver = {
		.name = "eeprom_mini",
		.of_match_table = eeprom_mini_of_match,
	},
	.probe = eeprom_mini_probe,
	.id_table = eeprom_mini_id,
};
module_spi_driver(eeprom_mini_driver);

MODULE_DESCRIPTION("Minimal SPI EEPROM driver");
MODULE_LICENSE("GPL");

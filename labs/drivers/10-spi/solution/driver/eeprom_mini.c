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
	/* Held for a whole access: a busy chip ignores everything but RDSR */
	struct mutex lock;
	u32 size;
	u32 page_size;
	/*
	 * Header and data of one page write. spi_write() needs a buffer that
	 * DMA may use: allocated on its own, not on the stack.
	 */
	u8 *tx;
};

/* Poll until the chip has finished its write cycle. */
static int eeprom_mini_wait_ready(struct eeprom_mini *ee)
{
	ssize_t status;
	int ret;

	ret = read_poll_timeout(
		spi_w8r8, status, status < 0 || !(status & EEPROM_SR_BUSY),
		USEC_PER_MSEC, EEPROM_TIMEOUT_US, false, ee->spi, EEPROM_RDSR);
	if (status < 0)
		return status;
	return ret;
}

static int eeprom_mini_read(void *priv, unsigned int off, void *val,
			    size_t count)
{
	struct eeprom_mini *ee = priv;
	u8 header[EEPROM_HEADER] = { EEPROM_READ, off >> 8, off };

	/* sysfs stays within the size, other users of nvmem need not. */
	if (off + count > ee->size)
		return -EINVAL;

	guard(mutex)(&ee->lock);
	/* The address counts up by itself for as long as the chip is selected.
	 */
	return spi_write_then_read(ee->spi, header, sizeof(header), val, count);
}

/* Write within one page: the chip cannot go past the end of it. */
static int eeprom_mini_write_page(struct eeprom_mini *ee, unsigned int off,
				  const u8 *buf, size_t count)
{
	int ret;

	/* Every write needs its own WREN, in its own chip select cycle. */
	ee->tx[0] = EEPROM_WREN;
	ret = spi_write(ee->spi, ee->tx, 1);
	if (ret)
		return ret;

	ee->tx[0] = EEPROM_WRITE;
	ee->tx[1] = off >> 8;
	ee->tx[2] = off;
	memcpy(ee->tx + EEPROM_HEADER, buf, count);
	/* The write cycle starts when the chip is deselected. */
	ret = spi_write(ee->spi, ee->tx, EEPROM_HEADER + count);
	if (ret)
		return ret;

	return eeprom_mini_wait_ready(ee);
}

static int eeprom_mini_write(void *priv, unsigned int off, void *val,
			     size_t count)
{
	struct eeprom_mini *ee = priv;
	const u8 *buf = val;

	if (off + count > ee->size)
		return -EINVAL;

	guard(mutex)(&ee->lock);
	while (count) {
		size_t room = ee->page_size - (off & (ee->page_size - 1));
		size_t n = min(count, room);
		int ret;

		ret = eeprom_mini_write_page(ee, off, buf, n);
		if (ret)
			return ret;
		off += n;
		buf += n;
		count -= n;
	}
	return 0;
}

static int eeprom_mini_probe(struct spi_device *spi)
{
	struct nvmem_config config = {
		.dev = &spi->dev,
		.name = "mini-eeprom",
		/* Without this the core appends a number to the name. */
		.id = NVMEM_DEVID_NONE,
		.owner = THIS_MODULE,
		.type = NVMEM_TYPE_EEPROM,
		.root_only = true,
		.stride = 1,
		.word_size = 1,
		.reg_read = eeprom_mini_read,
		.reg_write = eeprom_mini_write,
	};
	struct device *dev = &spi->dev;
	struct eeprom_mini *ee;
	u32 width;
	int ret;

	ee = devm_kzalloc(dev, sizeof(*ee), GFP_KERNEL);
	if (!ee)
		return -ENOMEM;
	ee->spi = spi;

	ret = device_property_read_u32(dev, "size", &ee->size);
	if (ret)
		return dev_err_probe(dev, ret, "no size\n");
	ret = device_property_read_u32(dev, "pagesize", &ee->page_size);
	if (ret)
		return dev_err_probe(dev, ret, "no pagesize\n");
	ret = device_property_read_u32(dev, "address-width", &width);
	if (ret)
		return dev_err_probe(dev, ret, "no address-width\n");
	if (width != 16 || ee->size > SZ_64K || !is_power_of_2(ee->page_size))
		return dev_err_probe(dev, -EINVAL, "unsupported geometry\n");

	ee->tx = devm_kmalloc(dev, EEPROM_HEADER + ee->page_size, GFP_KERNEL);
	if (!ee->tx)
		return -ENOMEM;
	ret = devm_mutex_init(dev, &ee->lock);
	if (ret)
		return ret;

	/*
	 * The chip has no ID. A status that never says ready at least shows
	 * that something is wrong, such as a data line stuck high.
	 */
	ret = eeprom_mini_wait_ready(ee);
	if (ret)
		return dev_err_probe(dev, ret, "the chip is not ready\n");

	config.priv = ee;
	config.size = ee->size;
	return PTR_ERR_OR_ZERO(devm_nvmem_register(dev, &config));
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

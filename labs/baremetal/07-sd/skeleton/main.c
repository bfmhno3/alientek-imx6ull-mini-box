#include <stddef.h>
#include <stdint.h>

#include "clock.h"
#include "irq.h"
#include "printf.h"
#include "sd.h"
#include "timer.h"
#include "uart.h"

#define BUFFER ((uint8_t *)0x80000000)

/* The CRC32 of gzip, bit by bit */
static uint32_t crc32(const uint8_t *data, size_t len)
{
	uint32_t crc = 0xffffffff;

	while (len--) {
		crc ^= *data++;
		for (int bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ (0xedb88320 & (0u - (crc & 1)));
	}

	return ~crc;
}

static void read_and_report(uint32_t lba, uint32_t count)
{
	int err = sd_read(lba, count, BUFFER);

	if (err) {
		printf("lba %lu count %lu: error %d\n", lba, count, err);
		return;
	}
	printf("lba %lu count %lu crc32 %08lx\n", lba, count,
	       crc32(BUFFER, (size_t)count * SD_BLOCK_SIZE));
}

int main(void)
{
	int err;

	clock_init();
	uart_init();
	exceptions_init();
	timer_init();

	err = sd_init();
	if (err == SD_ERR_NO_CARD) {
		printf("no card\n");
		return 0;
	}
	if (err) {
		printf("sd: error %d\n", err);
		return 0;
	}
	printf("card: %s\n", sd_is_sdhc() ? "sdhc" : "sdsc");

	read_and_report(0, 1);
	read_and_report(2048, 128);
	read_and_report(2049, 300);
	printf("done\n");
	return 0;
}

/*
 * Read-only driver for the microSD slot on USDHC1, using CPU polling.
 *
 * There is deliberately no write function, and USDHC2, which holds the eMMC
 * with the factory system, is never touched.
 */
#ifndef SD_H
#define SD_H

#include <stdbool.h>
#include <stdint.h>

#define SD_BLOCK_SIZE 512

#define SD_ERR_NO_CARD (-1)
#define SD_ERR_TIMEOUT (-2)
#define SD_ERR_CMD (-3)
#define SD_ERR_DATA (-4)

/* Needs clock_init() and timer_init() first. Returns 0 or SD_ERR_*. */
int sd_init(void);
/* buf must be 4-byte aligned. Returns 0 or SD_ERR_*. */
int sd_read(uint32_t lba, uint32_t count, void *buf);
/* High capacity cards are addressed in blocks, older ones in bytes. */
bool sd_is_sdhc(void);

#endif

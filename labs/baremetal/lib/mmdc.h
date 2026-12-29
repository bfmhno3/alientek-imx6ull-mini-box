/*
 * Delay-line calibration of the DDR controller: one PHY, chip select 0, 16
 * bits. The controller must already be running and the caller must not be
 * executing from DDR. The calibration overwrites the start of DDR.
 */
#ifndef MMDC_H
#define MMDC_H

#include <stdint.h>

#define MMDC_CAL_TIMEOUT (1u << 0)
#define MMDC_CAL_GATING (1u << 1)
#define MMDC_CAL_READ (1u << 2)
#define MMDC_CAL_WRITE (1u << 3)

struct mmdc_cal {
	uint32_t gating; /* MPDGCTRL0 */
	uint32_t read;	 /* MPRDDLCTL */
	uint32_t write;	 /* MPWRDLCTL */
};

/*
 * Needs timer_init() first. Returns a mask of MMDC_CAL_*, 0 on success. cal
 * gets the register values in effect afterwards: the old ones if anything
 * failed.
 */
uint32_t mmdc_calibrate(struct mmdc_cal *cal);

#endif

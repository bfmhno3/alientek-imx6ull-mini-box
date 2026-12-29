/* Clock tree setup and the resulting root clock rates. */
#ifndef CLOCK_H
#define CLOCK_H

#include <stdint.h>

/*
 * Put the roots the labs use into a known state: ARM 396 MHz, PERCLK 24 MHz,
 * UART 80 MHz.
 */
void clock_init(void);

/* Current rates, computed from the CCM registers. 0: not supported. */
uint32_t clock_arm_hz(void);
uint32_t clock_ipg_hz(void);
uint32_t clock_perclk_hz(void);
uint32_t clock_uart_hz(void);

#endif

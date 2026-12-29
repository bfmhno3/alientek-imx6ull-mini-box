/* GPT1 as a free-running microsecond counter, EPIT1 as a periodic tick. */
#ifndef TIMER_H
#define TIMER_H

#include <stdint.h>

/* Both need clock_init() first. */
void timer_init(void);
/* Wraps every 2^32 us, about 71 minutes. */
uint32_t time_us(void);
void delay_us(uint32_t us);

/* Needs gic_init() first. Ticks arrive once interrupts are enabled. */
void tick_init(uint32_t hz);
uint32_t ticks(void);

#endif

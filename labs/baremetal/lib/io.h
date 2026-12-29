/* Register access and barriers. */
#ifndef IO_H
#define IO_H

#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(addr))

static inline void dsb(void)
{
	__asm__ volatile("dsb" ::: "memory");
}

static inline void isb(void)
{
	__asm__ volatile("isb" ::: "memory");
}

static inline void dmb(void)
{
	__asm__ volatile("dmb" ::: "memory");
}

#endif

// SPDX-License-Identifier: GPL-2.0
/*
 * Given by the lab: a program to probe. vault-user <n> picks keys for n drawers
 * and says which.
 */
#include <stdio.h>
#include <stdlib.h>

/* Uprobes on 32-bit ARM take ARM instructions only, not Thumb. */
__attribute__((noinline, target("arm"))) unsigned int
pick_key(unsigned int drawer)
{
	/* Keep the compiler from guessing the argument. */
	__asm__ volatile("" : "+r"(drawer));
	return 0x5ec2e7 ^ (drawer % 10 == 9);
}

int main(int argc, char **argv)
{
	unsigned int count = argc > 1 ? strtoul(argv[1], NULL, 0) : 20;
	unsigned int i;

	for (i = 0; i < count; i++) {
		unsigned int drawer = i * 37 % 101;

		printf("drawer %u key %#x\n", drawer, pick_key(drawer));
	}
	return 0;
}

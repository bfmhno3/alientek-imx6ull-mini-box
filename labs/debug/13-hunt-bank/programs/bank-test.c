// SPDX-License-Identifier: GPL-2.0
/*
 * bank-test balances | transfer <from> <to> <amount>: one operation.
 * bank-test one: check single transfers.
 * bank-test run: four processes make 300 random transfers each; then compare
 * the balances. Gives up after 60 s.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "bank.h"

#define PROCESSES 4
#define TRANSFERS 300

static int fd;

static int transfer(__u32 from, __u32 to, __u32 amount)
{
	struct bank_transfer t = { from, to, amount };

	return ioctl(fd, BANK_TRANSFER, &t) ? errno : 0;
}

static struct bank_balances balances(void)
{
	struct bank_balances b;

	if (ioctl(fd, BANK_BALANCES, &b)) {
		perror("BANK_BALANCES");
		exit(1);
	}
	return b;
}

static void show(struct bank_balances b)
{
	long sum = 0;
	int i;

	for (i = 0; i < BANK_ACCOUNTS; i++) {
		printf("%d ", b.balance[i]);
		sum += b.balance[i];
	}
	printf("total %ld\n", sum);
}

static int one(void)
{
	struct bank_balances before = balances(), after;
	int error = transfer(0, 1, 100);

	after = balances();
	if (!error && after.balance[0] == before.balance[0] - 100 &&
	    after.balance[1] == before.balance[1] + 100)
		printf("pass: a transfer moves the amount\n");
	else
		printf("fail: transfer of 100: %s\n", strerror(error));
	error = transfer(1, 0, after.balance[1] + 1);
	if (error == ENOSPC)
		printf("pass: more than the balance is refused\n");
	else
		printf("fail: more than the balance: %s\n", strerror(error));
	transfer(1, 0, 100);
	return 0;
}

static void customer(unsigned int seed)
{
	int i;

	srand(seed);
	for (i = 0; i < TRANSFERS; i++) {
		__u32 from = rand() % BANK_ACCOUNTS;
		__u32 to = (from + 1 + rand() % (BANK_ACCOUNTS - 1)) %
			   BANK_ACCOUNTS;
		int error = transfer(from, to, 1 + rand() % 100);

		if (error && error != ENOSPC) {
			printf("fail: transfer: %s\n", strerror(error));
			exit(1);
		}
	}
}

static int run(void)
{
	long before = 0, after = 0;
	struct bank_balances b = balances();
	int i, tries, left = PROCESSES, negative = 0;

	for (i = 0; i < BANK_ACCOUNTS; i++)
		before += b.balance[i];
	for (i = 0; i < PROCESSES; i++) {
		if (!fork()) {
			customer(i + 1);
			exit(0);
		}
	}
	for (tries = 0; left && tries < 600; tries++) {
		int status;

		while (waitpid(-1, &status, WNOHANG) > 0) {
			if (status)
				return 1;
			left--;
		}
		usleep(100000);
	}
	if (left) {
		printf("fail: not finished after 60 s\n");
		return 1;
	}
	b = balances();
	for (i = 0; i < BANK_ACCOUNTS; i++) {
		after += b.balance[i];
		negative |= b.balance[i] < 0;
	}
	if (after == before)
		printf("pass: the total is unchanged\n");
	else
		printf("fail: the total went from %ld to %ld\n", before, after);
	if (!negative)
		printf("pass: no balance is below zero\n");
	else
		printf("fail: a balance is below zero\n");
	return 0;
}

int main(int argc, char **argv)
{
	fd = open("/dev/bank", O_RDWR);
	if (fd < 0) {
		perror("/dev/bank");
		return 1;
	}
	if (argc == 2 && !strcmp(argv[1], "balances")) {
		show(balances());
		return 0;
	}
	if (argc == 5 && !strcmp(argv[1], "transfer")) {
		int error =
			transfer(atoi(argv[2]), atoi(argv[3]), atoi(argv[4]));

		printf("%s\n", strerror(error));
		return !!error;
	}
	if (argc == 2 && !strcmp(argv[1], "one"))
		return one();
	if (argc == 2 && !strcmp(argv[1], "run"))
		return run();
	fprintf(stderr,
		"usage: %s balances | transfer <from> <to> <amount> | one | "
		"run\n",
		argv[0]);
	return 1;
}

// SPDX-License-Identifier: GPL-2.0
/*
 * Try mini0 and mini1 from user space.
 *
 * pairnet-test link <interface>          what ethtool's get_link says
 * pairnet-test burst <from> <to>         fill the ring faster than it drains
 * pairnet-test down <from> <to>          take <to> down while its ring is full
 * pairnet-test flood <address> <seconds> send UDP datagrams as fast as possible
 *
 * burst and down need both interfaces up in this network namespace, IPv6 off on
 * them so that nothing else is sent, and threaded NAPI on <to>
 * (/sys/class/net/<to>/threaded). This program runs with a real-time priority,
 * so the NAPI thread cannot run until the program sleeps.
 */
#include <arpa/inet.h>
#include <linux/ethtool.h>
#include <linux/if_packet.h>
#include <linux/sockios.h>
#include <net/if.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "pairnet.h"

#define FRAMES 150
#define ETHERTYPE 0x88b5 /* reserved for local experiments */

struct counters {
	long tx, rx, tx_dropped, rx_dropped;
};

static void check(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "pass" : "fail", what);
}

static void die(const char *what)
{
	perror(what);
	exit(1);
}

static long statistic(const char *interface, const char *name)
{
	char path[128];
	long n;
	FILE *f;

	snprintf(path, sizeof(path), "/sys/class/net/%s/statistics/%s",
		 interface, name);
	f = fopen(path, "r");
	if (!f || fscanf(f, "%ld", &n) != 1)
		die(path);
	fclose(f);
	return n;
}

static struct counters counters(const char *from, const char *to)
{
	struct counters c = {
		.tx = statistic(from, "tx_packets"),
		.rx = statistic(to, "rx_packets"),
		.tx_dropped = statistic(from, "tx_dropped"),
		.rx_dropped = statistic(to, "rx_dropped"),
	};

	return c;
}

static int control(const char *interface, unsigned long request,
		   struct ifreq *ifr)
{
	int fd = socket(AF_INET, SOCK_DGRAM, 0), ret;

	if (fd < 0)
		die("socket");
	snprintf(ifr->ifr_name, sizeof(ifr->ifr_name), "%s", interface);
	ret = ioctl(fd, request, ifr);
	close(fd);
	return ret;
}

static void set_up(const char *interface, int up)
{
	struct ifreq ifr = { 0 };

	if (control(interface, SIOCGIFFLAGS, &ifr))
		die("SIOCGIFFLAGS");
	if (up)
		ifr.ifr_flags |= IFF_UP;
	else
		ifr.ifr_flags &= ~IFF_UP;
	if (control(interface, SIOCSIFFLAGS, &ifr))
		die("SIOCSIFFLAGS");
}

/*
 * Somebody has to take the frames on <to>: the stack counts a frame that nobody
 * wants as dropped. Nothing is read; what does not fit the socket is discarded
 * without being counted on the interface.
 */
static void listen_on(const char *to)
{
	struct sockaddr_ll address = { .sll_family = AF_PACKET,
				       .sll_protocol = htons(ETHERTYPE) };
	int fd = socket(AF_PACKET, SOCK_RAW, 0);

	address.sll_ifindex = if_nametoindex(to);
	if (fd < 0 || bind(fd, (struct sockaddr *)&address, sizeof(address)))
		die("listen");
}

/*
 * Queue <count> frames on <from>, addressed to <to>, without ever sleeping. The
 * socket stays open until the program exits: closing a packet socket sleeps.
 */
static void send_frames(const char *from, const char *to, int count)
{
	struct sockaddr_ll address = { .sll_family = AF_PACKET };
	unsigned char frame[100] = { 0 };
	struct ifreq ifr = { 0 };
	int fd, i, size = 1 << 20;

	fd = socket(AF_PACKET, SOCK_RAW, 0);
	if (fd < 0)
		die("socket");
	/* Every frame stays charged to the socket until it is received. */
	setsockopt(fd, SOL_SOCKET, SO_SNDBUFFORCE, &size, sizeof(size));

	if (control(to, SIOCGIFHWADDR, &ifr))
		die("SIOCGIFHWADDR");
	memcpy(frame, ifr.ifr_hwaddr.sa_data, 6);
	frame[12] = ETHERTYPE >> 8;
	frame[13] = ETHERTYPE & 0xff;
	address.sll_ifindex = if_nametoindex(from);

	for (i = 0; i < count; i++)
		if (sendto(fd, frame, sizeof(frame), MSG_DONTWAIT,
			   (struct sockaddr *)&address,
			   sizeof(address)) != sizeof(frame))
			die("sendto");
}

static void real_time(void)
{
	struct sched_param param = { .sched_priority = 10 };

	if (sched_setscheduler(0, SCHED_FIFO, &param))
		die("sched_setscheduler");
}

static void burst(const char *from, const char *to)
{
	struct counters before, queued, after;

	listen_on(to);
	real_time();
	before = counters(from, to);
	send_frames(from, to, FRAMES);
	queued = counters(from, to);
	sleep(1);
	after = counters(from, to);

	printf("sent %d: at once tx %ld, later tx %ld, rx %ld, dropped "
	       "%ld+%ld\n",
	       FRAMES, queued.tx - before.tx, after.tx - before.tx,
	       after.rx - before.rx, after.tx_dropped - before.tx_dropped,
	       after.rx_dropped - before.rx_dropped);
	check(queued.tx - before.tx == PAIRNET_RING && queued.rx == before.rx,
	      "the queue stops when the ring is full");
	check(after.tx - before.tx == FRAMES && after.rx - before.rx == FRAMES,
	      "every frame arrives once the queue is woken");
	check(after.rx - before.rx == FRAMES &&
		      after.tx_dropped == before.tx_dropped &&
		      after.rx_dropped == before.rx_dropped,
	      "a full ring drops nothing");
}

static void down(const char *from, const char *to)
{
	struct counters before, after;
	long delivered, dropped;

	listen_on(to);
	real_time();
	before = counters(from, to);
	send_frames(from, to, PAIRNET_RING);
	set_up(to, 0);
	set_up(to, 1);
	sleep(2);
	after = counters(from, to);
	delivered = after.rx - before.rx;
	dropped = after.rx_dropped - before.rx_dropped;

	printf("ring of %d: received %ld, dropped %ld\n", PAIRNET_RING,
	       delivered, dropped);
	check(dropped > 0 && delivered + dropped == PAIRNET_RING,
	      "frames left in the ring are dropped and counted at down");

	before = after;
	send_frames(from, to, FRAMES);
	sleep(1);
	after = counters(from, to);
	check(after.rx - before.rx == FRAMES,
	      "the ring works again after down and up");
}

static void get_link(const char *interface)
{
	struct ethtool_value value = { .cmd = ETHTOOL_GLINK };
	struct ifreq ifr = { .ifr_data = (char *)&value };

	if (control(interface, SIOCETHTOOL, &ifr))
		die("ETHTOOL_GLINK");
	printf("link %u\n", value.data);
}

/* Errors are expected: the other end of the test takes the link down. */
static void flood(const char *host, int seconds)
{
	struct sockaddr_in address = { .sin_family = AF_INET,
				       .sin_port = htons(5001) };
	int fd = socket(AF_INET, SOCK_DGRAM, 0);
	time_t end = time(NULL) + seconds;
	static char data[1000];

	if (fd < 0 || inet_pton(AF_INET, host, &address.sin_addr) != 1)
		die("flood");
	while (time(NULL) < end)
		sendto(fd, data, sizeof(data), 0, (struct sockaddr *)&address,
		       sizeof(address));
	close(fd);
}

int main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "link"))
		get_link(argv[2]);
	else if (argc == 4 && !strcmp(argv[1], "burst"))
		burst(argv[2], argv[3]);
	else if (argc == 4 && !strcmp(argv[1], "down"))
		down(argv[2], argv[3]);
	else if (argc == 4 && !strcmp(argv[1], "flood"))
		flood(argv[2], atoi(argv[3]));
	else
		return 2;
	return 0;
}

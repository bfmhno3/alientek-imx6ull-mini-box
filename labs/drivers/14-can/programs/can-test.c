// SPDX-License-Identifier: GPL-2.0
/*
 * Exercise CAN interfaces from user space. The interfaces have to be configured
 * and up.
 *
 * can-test info <if>                what "ip -details link show" would print
 * can-test frames <from> <to>       standard and extended identifiers, DLC 0-8
 * can-test burst <from> <to> <n>    n numbered frames as fast as possible
 * can-test loopback <if> <other>    <if> is in loopback mode, <other> is not
 * can-test listen <if> <other>      <if> is in listen-only mode, <other> is not
 *
 * With one interface and another node on a real bus:
 *
 * can-test send <if> <n>            n numbered frames with identifier 0x123
 * can-test dump <if>                print what arrives, until interrupted
 */
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <linux/can.h>
#include <linux/can/netlink.h>
#include <linux/can/raw.h>
#include <linux/if_link.h>
#include <linux/rtnetlink.h>

#define TIMEOUT_MS 1000
#define QUIET_MS 200

static void check(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "pass" : "fail", what);
}

static void die(const char *what)
{
	printf("fail: %s: %s\n", what, strerror(errno));
	exit(1);
}

static unsigned int ifindex(const char *name)
{
	unsigned int index = if_nametoindex(name);

	if (!index)
		die(name);
	return index;
}

static int open_can(const char *name)
{
	struct sockaddr_can addr = { .can_family = AF_CAN };
	int fd = socket(PF_CAN, SOCK_RAW, CAN_RAW);
	int size = 8 << 20;

	if (fd < 0)
		die("socket");
	/* Room for a whole burst, should the reader fall behind */
	if (setsockopt(fd, SOL_SOCKET, SO_RCVBUFFORCE, &size, sizeof(size)))
		die("SO_RCVBUFFORCE");
	addr.can_ifindex = ifindex(name);
	if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)))
		die(name);
	return fd;
}

/* One frame, or 0 if none arrives in time */
static int receive(int fd, struct can_frame *frame, int timeout_ms)
{
	struct pollfd p = { .fd = fd, .events = POLLIN };

	if (poll(&p, 1, timeout_ms) != 1)
		return 0;
	return read(fd, frame, sizeof(*frame)) == sizeof(*frame);
}

/* The queue of a CAN interface is short: a full one says ENOBUFS. */
static int try_send(int fd, const struct can_frame *frame)
{
	if (write(fd, frame, sizeof(*frame)) == sizeof(*frame))
		return 1;
	if (errno != ENOBUFS)
		die("write");
	return 0;
}

static void send_frame(int fd, const struct can_frame *frame)
{
	int tries = 1000;

	while (!try_send(fd, frame)) {
		if (!tries--)
			die("the transmit queue stays full");
		usleep(1000);
	}
}

static int same(const struct can_frame *a, const struct can_frame *b)
{
	return a->can_id == b->can_id && a->len == b->len &&
	       !memcmp(a->data, b->data, a->len);
}

static struct can_frame make_frame(canid_t id, int len)
{
	struct can_frame frame = { .can_id = id, .len = len };
	int i;

	for (i = 0; i < len; i++)
		frame.data[i] = 0x11 * (i + 1) + len;
	return frame;
}

/*
 * Send one frame and see it arrive, once and unchanged. @echo, unless negative,
 * is another socket on the sending interface: it gets the local echo.
 */
static int passes(int from, int to, int echo, int *echoed, canid_t id, int len)
{
	struct can_frame sent = make_frame(id, len), got;

	send_frame(from, &sent);
	if (!receive(to, &got, TIMEOUT_MS)) {
		printf("id %08x len %d: nothing received\n", id, len);
		return 0;
	}
	if (!same(&sent, &got)) {
		printf("id %08x len %d: received id %08x len %d data %02x %02x "
		       "...\n",
		       id, len, got.can_id, got.len, got.data[0], got.data[1]);
		return 0;
	}
	if (echo >= 0 &&
	    (!receive(echo, &got, TIMEOUT_MS) || !same(&sent, &got)))
		*echoed = 0;
	return 1;
}

static void test_frames(const char *from_name, const char *to_name)
{
	static const canid_t ids[] = {
		0,
		0x123,
		CAN_SFF_MASK,
		0 | CAN_EFF_FLAG,
		0x123 | CAN_EFF_FLAG,
		0x12345678 | CAN_EFF_FLAG,
		CAN_EFF_MASK | CAN_EFF_FLAG,
	};
	int from = open_can(from_name), to = open_can(to_name);
	int echo = open_can(from_name);
	int ok_std = 1, ok_ext = 1, ok_len = 1, echoed = 1;
	struct can_frame frame;
	unsigned int i;
	int len;

	for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
		if (ids[i] & CAN_EFF_FLAG)
			ok_ext &= passes(from, to, echo, &echoed, ids[i], 8);
		else
			ok_std &= passes(from, to, echo, &echoed, ids[i], 8);
	}
	for (len = 0; len <= 8; len++) {
		ok_len &= passes(from, to, echo, &echoed, 0x456, len);
		ok_len &= passes(from, to, echo, &echoed,
				 0x1abcdef0 | CAN_EFF_FLAG, len);
	}
	check(ok_std, "standard identifiers arrive unchanged");
	check(ok_ext, "extended identifiers arrive unchanged");
	check(ok_len, "data lengths 0 to 8 arrive unchanged");
	check(!receive(to, &frame, QUIET_MS), "nothing else is received");
	check(echoed && !receive(echo, &frame, QUIET_MS),
	      "another socket on the sender sees each frame once");
}

static void test_burst(const char *from_name, const char *to_name, uint32_t n)
{
	int from = open_can(from_name), to = open_can(to_name);
	uint32_t sent = 0, received = 0;
	struct can_frame frame;
	int in_order = 1;

	while (received < n) {
		int progress = 0;

		if (sent < n) {
			frame = (struct can_frame){ .can_id =
							    sent & CAN_SFF_MASK,
						    .len = 8 };
			memcpy(frame.data, &sent, sizeof(sent));
			frame.data[7] = ~frame.data[0];
			if (try_send(from, &frame)) {
				sent++;
				progress = 1;
			}
		}
		/* Wait only when there is nothing to send. */
		while (receive(to, &frame,
			       progress || sent < n ? 0 : TIMEOUT_MS)) {
			uint32_t seq;

			memcpy(&seq, frame.data, sizeof(seq));
			if (seq != received ||
			    frame.can_id != (seq & CAN_SFF_MASK) ||
			    frame.len != 8 ||
			    frame.data[7] != (uint8_t)~frame.data[0]) {
				if (in_order)
					printf("frame %u is out of place, "
					       "expected %u\n",
					       seq, received);
				in_order = 0;
			}
			received++;
			progress = 1;
		}
		if (!progress) {
			static int idle;

			if (++idle > 5000)
				break;
			usleep(200);
		}
	}
	printf("sent %u, received %u\n", sent, received);
	check(sent == n && received == n, "no frame is lost");
	check(in_order, "the frames arrive in order");
}

static void test_loopback(const char *name, const char *other_name)
{
	int fd = open_can(name), other = open_can(other_name);
	struct can_frame sent = make_frame(0x321, 8), got;
	int once;

	/*
	 * A socket does not get the local echo of what it sent itself. What it
	 * does receive here came back through the controller.
	 */
	send_frame(fd, &sent);
	once = receive(fd, &got, TIMEOUT_MS) && same(&sent, &got);
	check(once, "in loopback mode a frame comes back to its sender");
	check(once && !receive(fd, &got, QUIET_MS), "it comes back once");
	check(!receive(other, &got, QUIET_MS),
	      "in loopback mode nothing goes out on the bus");
}

static void test_listen(const char *name, const char *other_name)
{
	int fd = open_can(name), other = open_can(other_name);
	struct can_frame frame = make_frame(0x222, 4);

	check(passes(other, fd, -1, NULL, 0x111, 8),
	      "a listen-only controller receives");
	send_frame(fd, &frame);
	check(!receive(other, &frame, 2 * QUIET_MS),
	      "a listen-only controller sends nothing");
}

static void send_numbered(const char *name, uint32_t n)
{
	int fd = open_can(name);
	uint32_t i;

	for (i = 0; i < n; i++) {
		struct can_frame frame = { .can_id = 0x123, .len = 4 };

		memcpy(frame.data, &i, sizeof(i));
		send_frame(fd, &frame);
	}
}

static void dump(const char *name)
{
	int fd = open_can(name), i;
	struct can_frame frame;

	while (read(fd, &frame, sizeof(frame)) == sizeof(frame)) {
		int extended = !!(frame.can_id & CAN_EFF_FLAG);

		printf("%0*X [%u]", extended ? 8 : 3,
		       frame.can_id & (extended ? CAN_EFF_MASK : CAN_SFF_MASK),
		       frame.len);
		if (frame.can_id & CAN_RTR_FLAG)
			printf(" remote request");
		else
			for (i = 0; i < frame.len; i++)
				printf(" %02X", frame.data[i]);
		printf("\n");
	}
}

static void print_info(const char *name)
{
	static const char *const states[] = {
		"error-active", "error-warning", "error-passive",
		"bus-off",	"stopped",	 "sleeping",
	};
	struct {
		struct nlmsghdr n;
		struct ifinfomsg i;
	} req = {
		.n = {
			.nlmsg_len = sizeof(req),
			.nlmsg_type = RTM_GETLINK,
			.nlmsg_flags = NLM_F_REQUEST,
		},
		.i = { .ifi_index = ifindex(name) },
	};
	static char buf[16384] __attribute__((aligned(NLMSG_ALIGNTO)));
	struct nlmsghdr *n = (struct nlmsghdr *)buf;
	int fd = socket(AF_NETLINK, SOCK_RAW, NETLINK_ROUTE);
	struct rtattr *a, *b, *c;
	int link_len, info_len, attr_len;
	ssize_t len;

	if (fd < 0 || send(fd, &req, sizeof(req), 0) < 0)
		die("netlink");
	len = recv(fd, buf, sizeof(buf), 0);
	if (len < 0 || !NLMSG_OK(n, len) || n->nlmsg_type != RTM_NEWLINK)
		die("netlink");

	a = IFLA_RTA(NLMSG_DATA(n));
	link_len = IFLA_PAYLOAD(n);
	for (; RTA_OK(a, link_len); a = RTA_NEXT(a, link_len)) {
		if (a->rta_type != IFLA_LINKINFO)
			continue;
		b = RTA_DATA(a);
		info_len = RTA_PAYLOAD(a);
		for (; RTA_OK(b, info_len); b = RTA_NEXT(b, info_len)) {
			if (b->rta_type != IFLA_INFO_DATA)
				continue;
			c = RTA_DATA(b);
			attr_len = RTA_PAYLOAD(b);
			for (; RTA_OK(c, attr_len); c = RTA_NEXT(c, attr_len)) {
				const void *data = RTA_DATA(c);

				if (c->rta_type == IFLA_CAN_BITTIMING) {
					const struct can_bittiming *bt = data;

					printf("bitrate %u sample-point %u\n",
					       bt->bitrate, bt->sample_point);
				} else if (c->rta_type == IFLA_CAN_STATE) {
					uint32_t state =
						*(const uint32_t *)data;

					if (state <
					    sizeof(states) / sizeof(states[0]))
						printf("state %s\n",
						       states[state]);
				} else if (c->rta_type ==
					   IFLA_CAN_BERR_COUNTER) {
					const struct can_berr_counter *bec =
						data;

					printf("berr-counter tx %u rx %u\n",
					       bec->txerr, bec->rxerr);
				}
			}
		}
	}
	close(fd);
}

int main(int argc, char **argv)
{
	const char *cmd = argc > 2 ? argv[1] : "";

	setvbuf(stdout, NULL, _IOLBF, 0);
	if (!strcmp(cmd, "info") && argc == 3)
		print_info(argv[2]);
	else if (!strcmp(cmd, "frames") && argc == 4)
		test_frames(argv[2], argv[3]);
	else if (!strcmp(cmd, "burst") && argc == 5)
		test_burst(argv[2], argv[3], strtoul(argv[4], NULL, 0));
	else if (!strcmp(cmd, "loopback") && argc == 4)
		test_loopback(argv[2], argv[3]);
	else if (!strcmp(cmd, "listen") && argc == 4)
		test_listen(argv[2], argv[3]);
	else if (!strcmp(cmd, "send") && argc == 4)
		send_numbered(argv[2], strtoul(argv[3], NULL, 0));
	else if (!strcmp(cmd, "dump") && argc == 3)
		dump(argv[2]);
	else {
		fprintf(stderr,
			"usage: can-test info <if> | frames <from> <to> | "
			"burst <from> <to> <n> |\n"
			"       loopback <if> <other> | listen <if> <other> | "
			"send <if> <n> |\n"
			"       dump <if>\n");
		return 2;
	}
	return 0;
}

// SPDX-License-Identifier: GPL-2.0
/*
 * /dev/request hands work to a device and waits for it, with a time limit. The
 * device is simulated: it is done when the time the work takes has passed.
 */
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/ktime.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/sched/signal.h>
#include <linux/uaccess.h>

#include "request.h"

/* The status bit of the device */
static bool request_done(ktime_t ready)
{
	return ktime_compare(ktime_get(), ready) >= 0;
}

/*
 * Poll the device until it is done or the time limit has passed. Times in
 * nanoseconds need 64 bits: ktime_t has them on every machine.
 */
static int request_wait(ktime_t ready, u32 timeout_ms)
{
	ktime_t deadline = ktime_add_ms(ktime_get(), timeout_ms);

	while (!request_done(ready)) {
		if (ktime_after(ktime_get(), deadline))
			return -ETIMEDOUT;
		if (signal_pending(current))
			return -ERESTARTSYS;
		usleep_range(100, 200);
	}
	return 0;
}

static long request_ioctl(struct file *file, unsigned int cmd,
			  unsigned long arg)
{
	struct request_submit submit;

	if (cmd != REQ_SUBMIT)
		return -ENOTTY;
	if (copy_from_user(&submit, (void __user *)arg, sizeof(submit)))
		return -EFAULT;
	if (submit.work_us > REQ_WORK_MAX ||
	    submit.timeout_ms > REQ_TIMEOUT_MAX)
		return -EINVAL;
	return request_wait(ktime_add_us(ktime_get(), submit.work_us),
			    submit.timeout_ms);
}

static const struct file_operations request_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = request_ioctl,
};

static struct miscdevice request_device = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "request",
	.fops = &request_fops,
};

module_misc_device(request_device);

MODULE_DESCRIPTION("Debug lab: requests with a time limit");
MODULE_LICENSE("GPL");

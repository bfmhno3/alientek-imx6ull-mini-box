// SPDX-License-Identifier: GPL-2.0
/*
 * /dev/sessions: every open file is a session. SESS_START starts it, and a
 * delayed work expires it later. read() gives its name and state.
 */
#include <linux/atomic.h>
#include <linux/fs.h>
#include <linux/jiffies.h>
#include <linux/kref.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>

#include "sessions.h"

enum session_state { SESSION_IDLE, SESSION_RUNNING, SESSION_EXPIRED };

static const char *const state_names[] = { "idle", "running", "expired" };

/* Held by the open file, and by the expiry work while it is queued */
struct session {
	struct kref ref;
	struct mutex lock; /* protects state */
	struct delayed_work expiry;
	enum session_state state;
	char name[24];
};

static atomic_t next_id;

static void session_release(struct kref *ref)
{
	kfree(container_of(ref, struct session, ref));
}

static void session_put(struct session *session)
{
	kref_put(&session->ref, session_release);
}

static void session_expire(struct work_struct *work)
{
	struct session *session =
		container_of(to_delayed_work(work), struct session, expiry);

	mutex_lock(&session->lock);
	session->state = SESSION_EXPIRED;
	mutex_unlock(&session->lock);
	session_put(session);
}

/*
 * The caller holds a reference for the work. Success hands it to the work; on
 * failure it stays with the caller, who drops it.
 */
static int session_arm(struct session *session, unsigned int timeout_ms)
{
	if (!schedule_delayed_work(&session->expiry,
				   msecs_to_jiffies(timeout_ms)))
		return -EBUSY;
	return 0;
}

static int session_start(struct session *session, unsigned int timeout_ms)
{
	int err;

	if (!timeout_ms || timeout_ms > SESSION_TIMEOUT_MAX)
		return -EINVAL;

	mutex_lock(&session->lock);
	kref_get(&session->ref); /* for the expiry work */
	err = session_arm(session, timeout_ms);
	if (err)
		session_put(session);
	else
		session->state = SESSION_RUNNING;
	mutex_unlock(&session->lock);
	return err;
}

static int sessions_open(struct inode *inode, struct file *file)
{
	struct session *session = kzalloc(sizeof(*session), GFP_KERNEL);

	if (!session)
		return -ENOMEM;
	kref_init(&session->ref); /* for the open file */
	mutex_init(&session->lock);
	INIT_DELAYED_WORK(&session->expiry, session_expire);
	snprintf(session->name, sizeof(session->name), "session-%u",
		 atomic_inc_return(&next_id));
	file->private_data = session;
	return 0;
}

static int sessions_release(struct inode *inode, struct file *file)
{
	struct session *session = file->private_data;

	/* A work that is cancelled will not drop its reference itself. */
	if (cancel_delayed_work_sync(&session->expiry))
		session_put(session);
	session_put(session);
	return 0;
}

static ssize_t sessions_read(struct file *file, char __user *buf, size_t count,
			     loff_t *ppos)
{
	struct session *session = file->private_data;
	char line[48];
	int length;

	mutex_lock(&session->lock);
	length = scnprintf(line, sizeof(line), "%s %s\n", session->name,
			   state_names[session->state]);
	mutex_unlock(&session->lock);
	return simple_read_from_buffer(buf, count, ppos, line, length);
}

static long sessions_ioctl(struct file *file, unsigned int cmd,
			   unsigned long arg)
{
	u32 timeout_ms;

	if (cmd != SESS_START)
		return -ENOTTY;
	if (get_user(timeout_ms, (u32 __user *)arg))
		return -EFAULT;
	return session_start(file->private_data, timeout_ms);
}

static const struct file_operations sessions_fops = {
	.owner = THIS_MODULE,
	.open = sessions_open,
	.release = sessions_release,
	.read = sessions_read,
	.unlocked_ioctl = sessions_ioctl,
};

static struct miscdevice sessions_device = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "sessions",
	.fops = &sessions_fops,
};

module_misc_device(sessions_device);

MODULE_DESCRIPTION("Debug lab: sessions that expire");
MODULE_LICENSE("GPL");

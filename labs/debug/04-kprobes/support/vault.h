/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _VAULT_H
#define _VAULT_H

#include <linux/mutex.h>
#include <linux/types.h>

struct vault {
	struct mutex lock; /* protects the counters */
	u32 key;
	u64 stored, rejected, seals, seal_max_ns;
};

/* Not static, so that the compiler leaves their arguments as written here */
int vault_store(struct vault *v, u32 key, const char *name);
void vault_seal(struct vault *v);

#endif /* _VAULT_H */

// SPDX-License-Identifier: GPL-2.0
/* Two network interfaces, mini0 and mini1, joined back to back */
#include <linux/etherdevice.h>
#include <linux/ethtool.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/rtnetlink.h>
#include <linux/skbuff.h>
#include <linux/u64_stats_sync.h>

#include "pairnet.h"

/*
 * Frames on their way to one interface. There is one producer, the peer's
 * ndo_start_xmit, and one consumer, the NAPI poll of the receiver, so the two
 * indices need no lock. They count freely and are reduced when used.
 */
struct pairnet_ring {
	struct sk_buff *slot[PAIRNET_RING];
	unsigned int head; /* written by the producer */
	unsigned int tail; /* written by the consumer */
};

/* One writer each; the sequence count protects readers on 32-bit machines. */
struct pairnet_stats {
	u64_stats_t packets;
	u64_stats_t bytes;
	struct u64_stats_sync syncp;
};

struct pairnet_priv {
	struct net_device *dev;
	struct net_device *peer;
	struct napi_struct napi;
	struct pairnet_ring ring; /* frames to be received by dev */
	struct pairnet_stats rx;  /* written by the poll function */
	struct pairnet_stats tx;  /* written by ndo_start_xmit */
};

static struct net_device *pairnet_devs[2];

static netdev_tx_t pairnet_start_xmit(struct sk_buff *skb,
				      struct net_device *dev)
{
	/*
	 * TODO(lab): put the frame into the peer's ring, schedule the peer's
	 * NAPI, stop the queue when the ring is full, and count.
	 */
	dev_kfree_skb_any(skb);
	return NETDEV_TX_OK;
}

static int pairnet_poll(struct napi_struct *napi, int budget)
{
	/*
	 * TODO(lab): pass at most budget frames of our ring up the stack, wake
	 * the peer's queue, and complete only if the budget was not used up.
	 */
	napi_complete_done(napi, 0);
	return 0;
}

static int pairnet_open(struct net_device *dev)
{
	/* TODO(lab): NAPI, and the carrier of both ends */
	netif_start_queue(dev);
	return 0;
}

static int pairnet_stop(struct net_device *dev)
{
	/*
	 * TODO(lab): the carrier, NAPI, and the frames still in our ring. Who
	 * may still be putting one in?
	 */
	netif_stop_queue(dev);
	return 0;
}

/* TODO(lab): ndo_get_stats64 and the ethtool operation get_link */

static const struct net_device_ops pairnet_netdev_ops = {
	.ndo_open = pairnet_open,
	.ndo_stop = pairnet_stop,
	.ndo_start_xmit = pairnet_start_xmit,
	.ndo_set_mac_address = eth_mac_addr,
	.ndo_validate_addr = eth_validate_addr,
};

static struct net_device *pairnet_alloc(void)
{
	struct pairnet_priv *priv;
	struct net_device *dev;

	dev = alloc_netdev(sizeof(*priv), "mini%d", NET_NAME_ENUM, ether_setup);
	if (!dev)
		return NULL;

	dev->netdev_ops = &pairnet_netdev_ops;
	eth_hw_addr_random(dev);

	priv = netdev_priv(dev);
	priv->dev = dev;
	u64_stats_init(&priv->rx.syncp);
	u64_stats_init(&priv->tx.syncp);
	netif_napi_add_weight(dev, &priv->napi, pairnet_poll, PAIRNET_WEIGHT);
	return dev;
}

static int __init pairnet_init(void)
{
	struct pairnet_priv *priv;
	int i, ret;

	for (i = 0; i < 2; i++) {
		pairnet_devs[i] = pairnet_alloc();
		if (!pairnet_devs[i]) {
			ret = -ENOMEM;
			goto err_free;
		}
	}
	for (i = 0; i < 2; i++) {
		priv = netdev_priv(pairnet_devs[i]);
		priv->peer = pairnet_devs[!i];
	}

	/* Under one lock, so that nobody sees one end without the other. */
	rtnl_lock();
	ret = register_netdevice(pairnet_devs[0]);
	if (!ret) {
		ret = register_netdevice(pairnet_devs[1]);
		if (ret)
			unregister_netdevice(pairnet_devs[0]);
	}
	rtnl_unlock();
	if (ret)
		goto err_free;
	return 0;

err_free:
	/* free_netdev() also removes the NAPI instance. */
	for (i = 0; i < 2; i++)
		if (pairnet_devs[i])
			free_netdev(pairnet_devs[i]);
	return ret;
}
module_init(pairnet_init);

static void __exit pairnet_exit(void)
{
	LIST_HEAD(list);
	int i;

	/*
	 * Both in one batch: all are closed before any goes away, and closing
	 * one touches the other. They may be in different network namespaces.
	 */
	rtnl_lock();
	for (i = 0; i < 2; i++)
		unregister_netdevice_queue(pairnet_devs[i], &list);
	unregister_netdevice_many(&list);
	rtnl_unlock();

	for (i = 0; i < 2; i++)
		free_netdev(pairnet_devs[i]);
}
module_exit(pairnet_exit);

MODULE_DESCRIPTION("A pair of connected network interfaces");
MODULE_LICENSE("GPL");

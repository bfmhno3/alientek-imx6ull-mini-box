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

static void pairnet_stats_add(struct pairnet_stats *stats, unsigned int packets,
			      unsigned int bytes)
{
	u64_stats_update_begin(&stats->syncp);
	u64_stats_add(&stats->packets, packets);
	u64_stats_add(&stats->bytes, bytes);
	u64_stats_update_end(&stats->syncp);
}

static void pairnet_stats_read(const struct pairnet_stats *stats, u64 *packets,
			       u64 *bytes)
{
	unsigned int start;

	do {
		start = u64_stats_fetch_begin(&stats->syncp);
		*packets = u64_stats_read(&stats->packets);
		*bytes = u64_stats_read(&stats->bytes);
	} while (u64_stats_fetch_retry(&stats->syncp, start));
}

static bool pairnet_ring_full(const struct pairnet_ring *ring)
{
	/* Pairs with the release of tail: the consumer has left the slot. */
	return ring->head - smp_load_acquire(&ring->tail) == PAIRNET_RING;
}

/*
 * The ring of the peer is full: stop our queue. The consumer may have made room
 * between the test and the stop and then not seen the queue stopped, so look
 * again.
 */
static void pairnet_stop_queue(struct net_device *dev,
			       const struct pairnet_ring *ring)
{
	netif_stop_queue(dev);
	/* Stop, then read tail. Pairs with the barrier in pairnet_poll(). */
	smp_mb();
	if (!pairnet_ring_full(ring))
		netif_start_queue(dev);
}

static netdev_tx_t pairnet_start_xmit(struct sk_buff *skb,
				      struct net_device *dev)
{
	struct pairnet_priv *priv = netdev_priv(dev);
	struct pairnet_priv *peer = netdev_priv(priv->peer);
	struct pairnet_ring *ring = &peer->ring;
	unsigned int len;

	if (!netif_running(priv->peer) || !pskb_may_pull(skb, ETH_HLEN)) {
		dev_core_stats_tx_dropped_inc(dev);
		dev_kfree_skb_any(skb);
		return NETDEV_TX_OK;
	}

	/* Only if the interface was brought up while the ring was still full */
	if (pairnet_ring_full(ring)) {
		pairnet_stop_queue(dev, ring);
		return NETDEV_TX_BUSY;
	}

	/* The skb belongs to the receiver as soon as head moves. */
	len = skb->len;
	skb_tx_timestamp(skb);
	ring->slot[ring->head % PAIRNET_RING] = skb;
	/* The slot must be filled before the consumer sees the new head. */
	smp_store_release(&ring->head, ring->head + 1);
	pairnet_stats_add(&priv->tx, 1, len);

	if (pairnet_ring_full(ring))
		pairnet_stop_queue(dev, ring);

	/* This is our "receive interrupt". */
	napi_schedule(&peer->napi);
	return NETDEV_TX_OK;
}

static int pairnet_poll(struct napi_struct *napi, int budget)
{
	struct pairnet_priv *priv =
		container_of(napi, struct pairnet_priv, napi);
	struct pairnet_ring *ring = &priv->ring;
	struct net_device *dev = priv->dev;
	unsigned int bytes = 0;
	struct sk_buff *skb;
	int done = 0;

	while (done < budget) {
		/* Pairs with the release of head: the slot is filled. */
		if (ring->tail == smp_load_acquire(&ring->head))
			break;
		skb = ring->slot[ring->tail % PAIRNET_RING];
		/* The slot must be read before the producer may reuse it. */
		smp_store_release(&ring->tail, ring->tail + 1);
		bytes += skb->len;
		done++;

		/* Forget what belongs to the sender's side of the wire. */
		skb_scrub_packet(skb,
				 !net_eq(dev_net(priv->peer), dev_net(dev)));
		skb->protocol = eth_type_trans(skb, dev);
		napi_gro_receive(napi, skb);
	}

	if (done) {
		pairnet_stats_add(&priv->rx, done, bytes);

		/* Advance tail, then read the queue's state: see the stop. */
		smp_mb();
		if (netif_queue_stopped(priv->peer) &&
		    netif_running(priv->peer))
			netif_wake_queue(priv->peer);
	}

	/* A full budget means there may be more: stay scheduled. */
	if (done < budget)
		napi_complete_done(napi, done);

	return done;
}

static int pairnet_open(struct net_device *dev)
{
	struct pairnet_priv *priv = netdev_priv(dev);

	napi_enable(&priv->napi);
	netif_start_queue(dev);
	/* The "cable" is there once both ends are up. */
	if (netif_running(priv->peer)) {
		netif_carrier_on(dev);
		netif_carrier_on(priv->peer);
	}
	return 0;
}

static int pairnet_stop(struct net_device *dev)
{
	struct pairnet_priv *priv = netdev_priv(dev);
	struct pairnet_ring *ring = &priv->ring;

	netif_stop_queue(dev);
	netif_carrier_off(dev);
	netif_carrier_off(priv->peer);
	/*
	 * netif_running(dev) is already false. Wait for a transmit of the peer
	 * that has seen it true; after that nothing enters our ring.
	 */
	synchronize_net();
	napi_disable(&priv->napi);

	while (ring->tail != ring->head) {
		dev_kfree_skb(ring->slot[ring->tail % PAIRNET_RING]);
		ring->tail++;
		dev_core_stats_rx_dropped_inc(dev);
	}
	/* The peer may have stopped its queue because our ring was full. */
	if (netif_running(priv->peer))
		netif_wake_queue(priv->peer);

	return 0;
}

static void pairnet_get_stats64(struct net_device *dev,
				struct rtnl_link_stats64 *stats)
{
	struct pairnet_priv *priv = netdev_priv(dev);

	pairnet_stats_read(&priv->rx, &stats->rx_packets, &stats->rx_bytes);
	pairnet_stats_read(&priv->tx, &stats->tx_packets, &stats->tx_bytes);
	/* The core adds what dev_core_stats_*_inc() counted. */
}

static const struct net_device_ops pairnet_netdev_ops = {
	.ndo_open = pairnet_open,
	.ndo_stop = pairnet_stop,
	.ndo_start_xmit = pairnet_start_xmit,
	.ndo_get_stats64 = pairnet_get_stats64,
	.ndo_set_mac_address = eth_mac_addr,
	.ndo_validate_addr = eth_validate_addr,
};

static const struct ethtool_ops pairnet_ethtool_ops = {
	.get_link = ethtool_op_get_link,
};

static struct net_device *pairnet_alloc(void)
{
	struct pairnet_priv *priv;
	struct net_device *dev;

	dev = alloc_netdev(sizeof(*priv), "mini%d", NET_NAME_ENUM, ether_setup);
	if (!dev)
		return NULL;

	dev->netdev_ops = &pairnet_netdev_ops;
	dev->ethtool_ops = &pairnet_ethtool_ops;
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
		netif_carrier_off(pairnet_devs[i]);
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

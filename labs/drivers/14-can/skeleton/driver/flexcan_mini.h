/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The part of the FlexCAN registers that flexcan_mini uses: chapter "Flexible
 * Controller Area Network (FLEXCAN)" of the i.MX6ULL reference manual.
 */
#ifndef FLEXCAN_MINI_H
#define FLEXCAN_MINI_H

#include <linux/bits.h>

/* Module configuration */
#define FLEXCAN_MCR 0x00
#define FLEXCAN_MCR_MDIS BIT(31)    /* module disable */
#define FLEXCAN_MCR_FRZ BIT(30)	    /* HALT may freeze */
#define FLEXCAN_MCR_FEN BIT(29)	    /* Rx FIFO enable */
#define FLEXCAN_MCR_HALT BIT(28)    /* enter freeze mode */
#define FLEXCAN_MCR_SOFTRST BIT(25) /* reads 1 until done */
#define FLEXCAN_MCR_FRZ_ACK BIT(24) /* in freeze mode */
#define FLEXCAN_MCR_SUPV BIT(23)
#define FLEXCAN_MCR_WRN_EN BIT(21)	/* warning interrupt flags */
#define FLEXCAN_MCR_LPM_ACK BIT(20)	/* disabled */
#define FLEXCAN_MCR_SRX_DIS BIT(17)	/* do not receive own frames */
#define FLEXCAN_MCR_IRMQ BIT(16)	/* a mask per mailbox */
#define FLEXCAN_MCR_MAXMB GENMASK(6, 0) /* last mailbox used */

/* Control 1: bit timing, modes, interrupt enables */
#define FLEXCAN_CTRL 0x04
#define FLEXCAN_CTRL_PRESDIV GENMASK(31, 24)
#define FLEXCAN_CTRL_RJW GENMASK(23, 22)
#define FLEXCAN_CTRL_PSEG1 GENMASK(21, 19)
#define FLEXCAN_CTRL_PSEG2 GENMASK(18, 16)
#define FLEXCAN_CTRL_BOFF_MSK BIT(15)
#define FLEXCAN_CTRL_ERR_MSK BIT(14)
#define FLEXCAN_CTRL_CLK_SRC BIT(13) /* 1: peripheral clock */
#define FLEXCAN_CTRL_LPB BIT(12)     /* loop back */
#define FLEXCAN_CTRL_TWRN_MSK BIT(11)
#define FLEXCAN_CTRL_RWRN_MSK BIT(10)
#define FLEXCAN_CTRL_BOFF_REC BIT(6) /* 1: no automatic recovery */
#define FLEXCAN_CTRL_LBUF BIT(4)     /* lowest mailbox sends first */
#define FLEXCAN_CTRL_LOM BIT(3)	     /* listen only */
#define FLEXCAN_CTRL_PROPSEG GENMASK(2, 0)

/* Acceptance masks. A 0 bit means "do not care". Writable in freeze mode only.
 */
#define FLEXCAN_RXMGMASK 0x10
#define FLEXCAN_RX14MASK 0x14
#define FLEXCAN_RX15MASK 0x18
#define FLEXCAN_RXFGMASK 0x48

/* Error counters */
#define FLEXCAN_ECR 0x1c
#define FLEXCAN_ECR_TXERR GENMASK(7, 0)
#define FLEXCAN_ECR_RXERR GENMASK(15, 8)

/* Error and status. Bits 15 to 10 are cleared by reading the register. */
#define FLEXCAN_ESR 0x20
#define FLEXCAN_ESR_TWRN_INT BIT(17) /* write 1 to clear */
#define FLEXCAN_ESR_RWRN_INT BIT(16) /* write 1 to clear */
#define FLEXCAN_ESR_BIT1_ERR BIT(15)
#define FLEXCAN_ESR_BIT0_ERR BIT(14)
#define FLEXCAN_ESR_ACK_ERR BIT(13)
#define FLEXCAN_ESR_CRC_ERR BIT(12)
#define FLEXCAN_ESR_FRM_ERR BIT(11)
#define FLEXCAN_ESR_STF_ERR BIT(10)
#define FLEXCAN_ESR_TX_WRN BIT(9) /* TXERR >= 96 */
#define FLEXCAN_ESR_RX_WRN BIT(8) /* RXERR >= 96 */
#define FLEXCAN_ESR_FLT_CONF                                                   \
	GENMASK(5, 4)		    /* 0 active, 1 passive, else bus off */
#define FLEXCAN_ESR_BOFF_INT BIT(2) /* write 1 to clear */
#define FLEXCAN_ESR_ERR_INT BIT(1)  /* write 1 to clear */

#define FLEXCAN_ESR_BUS_ERRORS GENMASK(15, 10)
#define FLEXCAN_ESR_INTS                                                       \
	(FLEXCAN_ESR_TWRN_INT | FLEXCAN_ESR_RWRN_INT | FLEXCAN_ESR_BOFF_INT |  \
	 FLEXCAN_ESR_ERR_INT)

/* Interrupt masks and flags: mailboxes 63-32 in the "2" registers, 31-0 in "1"
 */
#define FLEXCAN_IMASK2 0x24
#define FLEXCAN_IMASK1 0x28
#define FLEXCAN_IFLAG2 0x2c
#define FLEXCAN_IFLAG1 0x30 /* write 1 to clear */
/* With the Rx FIFO enabled, these bits of IFLAG1 belong to it. */
#define FLEXCAN_IFLAG1_FIFO_AVAILABLE BIT(5)
#define FLEXCAN_IFLAG1_FIFO_OVERFLOW BIT(7)

/* Control 2 */
#define FLEXCAN_CTRL2 0x34
#define FLEXCAN_CTRL2_RFFN GENMASK(27, 24) /* size of the ID filter table */

/*
 * Message buffers: 64 of 16 bytes each. Word 0 is control and status, word 1
 * the identifier, words 2 and 3 the data with the first byte on the wire in the
 * most significant byte.
 */
#define FLEXCAN_MB(n) (0x80 + 16 * (n))
#define FLEXCAN_MB_CTRL 0x0
#define FLEXCAN_MB_ID 0x4
#define FLEXCAN_MB_DATA 0x8
#define FLEXCAN_MB_COUNT 64

#define FLEXCAN_MB_CODE GENMASK(27, 24)
#define FLEXCAN_MB_CODE_TX_INACTIVE 0x8
#define FLEXCAN_MB_CODE_TX_DATA 0xc /* writing this sends */
#define FLEXCAN_MB_SRR BIT(22)
#define FLEXCAN_MB_IDE BIT(21) /* 29-bit identifier */
#define FLEXCAN_MB_RTR BIT(20)
#define FLEXCAN_MB_DLC GENMASK(19, 16)
/* A standard identifier is in bits 28-18 of word 1, an extended one in 28-0. */
#define FLEXCAN_MB_ID_STD GENMASK(28, 18)

/*
 * With the Rx FIFO and RFFN = 0, mailbox 0 is the FIFO's output, 1-5 are the
 * FIFO, 6-7 the ID filter table, and 8 is the first ordinary mailbox. Erratum
 * ERR005829 wants that one kept inactive and written twice after each send.
 */
#define FLEXCAN_MB_FIFO 0
#define FLEXCAN_MB_FILTER 6
#define FLEXCAN_MB_RESERVED 8
#define FLEXCAN_MB_TX 63
/* Bit of mailbox 63 in IFLAG2 and IMASK2 */
#define FLEXCAN_IFLAG2_TX BIT(FLEXCAN_MB_TX - 32)

#endif

/*
 * Where the loader of 08-boot-linux finds the kernel on the card and where it
 * puts it in memory. make-image.sh uses the same card layout.
 */
#ifndef BOOT_H
#define BOOT_H

/* Card sectors. The loader itself starts at sector 2, after the MBR. */
#define BOOT_DTB_SECTOR 2048
#define BOOT_ZIMAGE_SECTOR 4096

/*
 * Documentation/arch/arm/booting.rst: the zImage above 32 MiB into RAM, the
 * device tree above 128 MiB.
 */
#define BOOT_ZIMAGE_ADDR 0x82000000u
#define BOOT_DTB_ADDR 0x88000000u
#define BOOT_DTB_MAX (1u << 20)
/* Must not reach the device tree. */
#define BOOT_ZIMAGE_MAX (96u << 20)

#endif

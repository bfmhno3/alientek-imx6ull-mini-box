# The stand-in boot ROM and kernel that the checks run in QEMU. Usage: make OUT=<dir>
BAREMETAL := ../../baremetal
LIB := $(BAREMETAL)/lib
PAYLOAD_LD := $(BAREMETAL)/08-boot-linux/payload/payload.ld

CROSS_COMPILE := arm-none-eabi-
CC := $(CROSS_COMPILE)gcc
OBJCOPY := $(CROSS_COMPILE)objcopy
CFLAGS := -mcpu=cortex-a7 -marm -mfloat-abi=soft -mno-unaligned-access -std=gnu11 -O2 -g -Wall -Wextra \
	-Werror -ffreestanding -fno-common -fno-tree-loop-distribute-patterns -ffunction-sections -I$(LIB)
LDFLAGS := -nostdlib -Wl,--gc-sections -Wl,--build-id=none -Wl,--no-warn-rwx-segments

ROM_SRCS := $(LIB)/start.S bootrom.c $(addprefix $(LIB)/,sd.c clock.c timer.c uart.c printf.c)

all: $(OUT)/bootrom.elf $(OUT)/zImage

$(OUT):
	mkdir -p $@

$(OUT)/bootrom.elf: $(ROM_SRCS) bootrom.ld $(wildcard $(LIB)/*.h) | $(OUT)
	$(CC) $(CFLAGS) $(LDFLAGS) -Wl,-T,bootrom.ld -o $@ $(ROM_SRCS) -lgcc

$(OUT)/zImage.elf: zimage.S payload.c $(LIB)/uart.c $(PAYLOAD_LD) | $(OUT)
	$(CC) $(CFLAGS) -nostdlib -Wl,--build-id=none -Wl,--no-warn-rwx-segments -Wl,-T,$(PAYLOAD_LD) \
		-o $@ zimage.S payload.c $(LIB)/uart.c -lgcc

$(OUT)/zImage: $(OUT)/zImage.elf
	$(OBJCOPY) -O binary $< $@

.PHONY: all

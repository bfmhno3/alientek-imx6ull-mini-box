# Shared build rules. A lab Makefile sets NAME and OBJS, then includes this file.
CROSS_COMPILE := arm-none-eabi-
CC := $(CROSS_COMPILE)gcc
OBJCOPY := $(CROSS_COMPILE)objcopy
OBJDUMP := $(CROSS_COMPILE)objdump

BUILD := build
LDSCRIPT ?= $(NAME).ld
IMXCFG ?= imximage.cfg
ENTRY ?= 0x00908000

CPUFLAGS := -mcpu=cortex-a7 -marm -mfloat-abi=soft
CFLAGS := $(CPUFLAGS) -std=gnu11 -O2 -g -Wall -Wextra -Werror -ffreestanding -fno-common
ASFLAGS := $(CPUFLAGS) -g
LDFLAGS := $(CPUFLAGS) -nostdlib -Wl,-T,$(LDSCRIPT) -Wl,--build-id=none -Wl,--no-warn-rwx-segments -Wl,-Map,$(BUILD)/$(NAME).map

objs := $(addprefix $(BUILD)/,$(OBJS))

.PHONY: all clean
all: $(BUILD)/$(NAME).imx $(BUILD)/$(NAME).dis

$(BUILD):
	mkdir -p $@

$(BUILD)/%.o: %.c | $(BUILD)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

$(BUILD)/%.o: %.S | $(BUILD)
	$(CC) $(ASFLAGS) -MMD -MP -c -o $@ $<

$(BUILD)/$(NAME).elf: $(objs) $(LDSCRIPT)
	$(CC) $(LDFLAGS) -o $@ $(objs) -lgcc

$(BUILD)/$(NAME).dis: $(BUILD)/$(NAME).elf
	$(OBJDUMP) -d $< > $@

$(BUILD)/$(NAME).bin: $(BUILD)/$(NAME).elf
	$(OBJCOPY) -O binary $< $@

$(BUILD)/$(NAME).imx: $(BUILD)/$(NAME).bin $(IMXCFG)
	mkimage -T imximage -n $(IMXCFG) -e $(ENTRY) -d $< $@

clean:
	rm -rf $(BUILD)

-include $(objs:.o=.d)

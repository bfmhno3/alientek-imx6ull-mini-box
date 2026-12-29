# Shared build rules. A lab Makefile sets NAME and OBJS, then includes this file.
#
# A source file, linker script or image config is taken from the lab directory
# if it is there, and from lib/ otherwise. Copy a file from lib/ into your work
# directory to replace the shared one.
LIB := $(dir $(lastword $(MAKEFILE_LIST)))lib

CROSS_COMPILE := arm-none-eabi-
CC := $(CROSS_COMPILE)gcc
OBJCOPY := $(CROSS_COMPILE)objcopy
OBJDUMP := $(CROSS_COMPILE)objdump

BUILD := build
LDSCRIPT ?= $(NAME).ld
IMXCFG ?= imximage.cfg
ENTRY ?= 0x00908000

vpath %.c . $(LIB)
vpath %.S . $(LIB)
vpath %.ld . $(LIB)
vpath %.cfg . $(LIB)

# Unaligned accesses fault while the MMU is off.
CPUFLAGS := -mcpu=cortex-a7 -marm -mfloat-abi=soft -mno-unaligned-access
# Without -fno-tree-loop-distribute-patterns GCC may turn the loop inside
# memcpy() into a call to memcpy().
CFLAGS := $(CPUFLAGS) -std=gnu11 -O2 -g -Wall -Wextra -Werror -ffreestanding -fno-common \
	-fno-tree-loop-distribute-patterns -I$(LIB)
ASFLAGS := $(CPUFLAGS) -g -I$(LIB)
LDFLAGS = $(CPUFLAGS) -nostdlib -Wl,-T,$(filter %.ld,$^) -Wl,--build-id=none -Wl,--no-warn-rwx-segments -Wl,-Map,$(BUILD)/$(NAME).map

objs := $(addprefix $(BUILD)/,$(OBJS))

.PHONY: all clean FORCE
all: $(BUILD)/$(NAME).imx $(BUILD)/$(NAME).dis

$(BUILD):
	mkdir -p $@

# Adding or removing a local file changes which copy vpath picks, and the
# timestamps do not show it. Rebuild everything when the list changes.
local_files := $(sort $(wildcard *.c *.S *.ld *.cfg))

$(BUILD)/local-files: FORCE | $(BUILD)
	@echo '$(local_files)' | cmp -s - $@ || echo '$(local_files)' > $@

$(objs): $(BUILD)/local-files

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

$(BUILD)/$(NAME).imx: $(BUILD)/$(NAME).bin $(IMXCFG) $(BUILD)/local-files
	mkimage -T imximage -n $(filter %.cfg,$^) -e $(ENTRY) -d $< $@

clean:
	rm -rf $(BUILD)

-include $(objs:.o=.d)

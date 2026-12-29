# A stand-in for the kernel and its device tree, so that the check needs no
# kernel build: build/payload.zimage and build/payload.dtb.
vpath payload.c ../payload
vpath zimage.S ../payload

payload_objs := $(addprefix $(BUILD)/,zimage.o payload.o uart.o)

all: $(BUILD)/payload.zimage $(BUILD)/payload.dtb

$(payload_objs): $(BUILD)/local-files

$(BUILD)/payload.elf: $(payload_objs) ../payload/payload.ld
	$(CC) $(CPUFLAGS) -nostdlib -Wl,-T,../payload/payload.ld -Wl,--build-id=none -Wl,--no-warn-rwx-segments -o $@ $(payload_objs)

$(BUILD)/payload.zimage: $(BUILD)/payload.elf
	$(OBJCOPY) -O binary $< $@

# 5000 bytes, not a multiple of the sector size: the magic number, the total
# size, zeros and a marker in the last byte.
$(BUILD)/payload.dtb: | $(BUILD)
	{ printf '\320\015\376\355\000\000\023\210'; head -c 4991 /dev/zero; printf '\132'; } > $@

-include $(BUILD)/payload.d

# build/faults.elf runs the memory tests under test against faulty memory.
vpath faults.c ..

faults_objs := $(addprefix $(BUILD)/,start.o faults.o memtest.o clock.o uart.o printf.o)

all: $(BUILD)/faults.elf

$(faults_objs): $(BUILD)/local-files

$(BUILD)/faults.elf: $(faults_objs) $(LDSCRIPT)
	$(CC) $(LDFLAGS) -Wl,-Map,$(BUILD)/faults.map -o $@ $(faults_objs) -lgcc

-include $(BUILD)/faults.d

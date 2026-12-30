# Follow U-Boot from its first instruction to the command line. check.sh connects
# to QEMU, loads the symbols of u-boot and runs this file from the build output.

# 1. The boot ROM jumps here.
hbreak *_start
continue
printf "flow: _start pc=0x%08x\n", $pc

# 2. C code, on a stack in on-chip RAM. Stop at board_init_f and print:
#    flow: board_init_f sp=0x...
# TODO(lab): see arch/arm/lib/crt0.S.

# 3. Before U-Boot copies itself. Stop at relocate_code and print the new
#    address and the distance to it:
#    flow: relocate_code to=0x... off=0x...
# TODO(lab): both are in struct global_data; crt0.S says which register holds gd.

# 4. The copy at the top of DDR. Stop at board_init_r there and print:
#    flow: board_init_r pc=0x... sp=0x...
# TODO(lab): the symbols still point to the old place.

# 5. Debug the copy by name. Stop at main_loop and print:
#    flow: main_loop pc=0x...
# TODO(lab): see add-symbol-file in the GDB manual.

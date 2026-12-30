# Follow U-Boot from its first instruction to the command line. check.sh connects
# to QEMU, loads the symbols of u-boot and runs this file from the build output.

# 1. The boot ROM jumps here.
hbreak *_start
continue
printf "flow: _start pc=0x%08x\n", $pc

# 2. C code, on a stack in on-chip RAM.
tbreak board_init_f
continue
printf "flow: board_init_f sp=0x%08x\n", $sp

# 3. r9 holds gd, the global data. Read the offset before the move.
tbreak relocate_code
continue
set $gd = (struct global_data *)$r9
set $off = $gd->reloc_off
printf "flow: relocate_code to=0x%08x off=0x%08x\n", $gd->relocaddr, $off

# 4. The copy at the top of DDR. The symbols still point to the old place.
hbreak *((unsigned int)&board_init_r + $off)
continue
printf "flow: board_init_r pc=0x%08x sp=0x%08x\n", $pc, $sp

# 5. Load the symbols a second time, moved, to debug the copy by name.
add-symbol-file u-boot -o $off
hbreak *((unsigned int)&main_loop + $off)
continue
printf "flow: main_loop pc=0x%08x\n", $pc

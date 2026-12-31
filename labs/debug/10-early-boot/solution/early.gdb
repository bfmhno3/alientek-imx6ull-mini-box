# GDB is attached to a kernel that shows nothing on the serial port, through
# QEMU's stub here, through JTAG on the board. It runs in the lab's build
# directory.

# Attaching has stopped the processor where it happened to be.
python print("early: stuck in " + gdb.selected_frame().function().name)

# The log is in memory, whether or not any console has printed it.
lx-dmesg

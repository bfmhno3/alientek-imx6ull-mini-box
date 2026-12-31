# GDB is attached to the kernel, which stopped in the debugger. It runs in the
# lab's build directory, where support/ has the unstripped plant.ko.

# kgdb shows every task as a thread and tells its name; the current one is
# selected.
python print("kgdb: stopped comm=" + gdb.selected_thread().details)

# Load the symbols of the modules that are in the kernel.
lx-symbols support

# A temporary breakpoint: nothing has to step over it when the kernel goes on,
# which this kernel could only do in software.
tbreak plant_step
continue
printf "kgdb: step secret=%u target=%u\n", plant_state.secret, plant_state.target

set var plant_state.target = plant_state.secret
detach

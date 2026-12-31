# GDB is attached to the kernel, which stopped in the debugger. It runs in the
# lab's build directory, where support/ has the unstripped plant.ko.
#
# TODO(lab): print these lines, then let the kernel run on its way:
#   kgdb: stopped comm=<name of the current process>
#   kgdb: step secret=<value> target=<value>
# The second line is printed when the plant takes its next step, stopped in
# plant_step(). Then make the target right and detach.

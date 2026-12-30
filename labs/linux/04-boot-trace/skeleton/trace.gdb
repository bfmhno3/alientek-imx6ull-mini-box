# Follow Linux from the first instruction of zImage to the first one of /init.
# check.sh connects to QEMU, loads vmlinux, sets $user_entry to the entry point
# of busybox and runs this file.

# 1. QEMU loads zImage here and jumps to it, with the device tree in r2.
thbreak *0x80010000
continue
printf "flow: zImage pc=0x%08x r2=0x%08x\n", $pc, $r2

# 2. The first instruction of the decompressed kernel. Stop there and print:
#    flow: stext pc=0x...
# TODO(lab): the MMU is still off; see arch/arm/kernel/head.S.

# 3. The first C function. Stop at its first instruction and print:
#    flow: start_kernel pc=0x... sp=0x...
# TODO(lab): `break name` stops after the prologue, `break *name` does not.

# 4. The initcall of the serial driver. Print where it was called from:
#    flow: imx_uart_init pc=0x... caller=0x...
# TODO(lab): which register holds the return address at a function's entry?

# 5. The kernel is about to run /init. Print the address of the path:
#    flow: run_init_process pc=0x... path=0x...
# TODO(lab): the path is the first argument.

# 6. The first instruction in user mode, at $user_entry. Print:
#    flow: user pc=0x... cpsr=0x...
# TODO(lab): which field of cpsr says that this is user mode?

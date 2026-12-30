# Follow Linux from the first instruction of zImage to the first one of /init.
# check.sh connects to QEMU, loads vmlinux, sets $user_entry to the entry point
# of busybox and runs this file.

# 1. QEMU loads zImage here and jumps to it, with the device tree in r2.
thbreak *0x80010000
continue
printf "flow: zImage pc=0x%08x r2=0x%08x\n", $pc, $r2

# 2. The decompressed kernel. The MMU is off, so use the physical address.
thbreak *((unsigned int)&stext - 0x40000000)
continue
printf "flow: stext pc=0x%08x\n", $pc

# 3. The first C function, with the MMU on.
thbreak *start_kernel
continue
printf "flow: start_kernel pc=0x%08x sp=0x%08x\n", $pc, $sp

# 4. An initcall. lr still holds the return address at the first instruction.
thbreak *imx_uart_init
continue
printf "flow: imx_uart_init pc=0x%08x caller=0x%08x\n", $pc, $lr

# 5. The kernel is about to run /init. The path is the first argument.
thbreak *run_init_process
continue
printf "flow: run_init_process pc=0x%08x path=0x%08x\n", $pc, $r0
x/s $r0

# 6. The first instruction in user mode.
thbreak *$user_entry
continue
printf "flow: user pc=0x%08x cpsr=0x%08x\n", $pc, $cpsr

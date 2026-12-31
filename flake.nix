{
  description = "Embedded Linux from bare metal to Nix on the ALIENTEK i.MX6ULL Mini";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.11";

  outputs =
    { nixpkgs, ... }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];
      forEachSystem = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in
    {
      devShells = forEachSystem (
        pkgs:
        let
          cross = pkgs.pkgsCross.armv7l-hf-multiplatform;
          # perf links libelf statically. Debuginfod and zstd would pull in more
          # libraries than the labs need.
          userElfutils = (cross.elfutils.override { enableDebuginfod = false; }).overrideAttrs (old: {
            configureFlags = old.configureFlags ++ [ "--without-zstd" ];
          });
          # The i.MX6UL board of QEMU, with memory behind the registers it does not
          # model, which mainline U-Boot needs, and models of the ADC, the CAN
          # controllers, an SPI EEPROM and a touch controller for the driver labs, and
          # fixes for the watchdog control register and FlexCAN self-reception.
          qemu-imx6ull =
            (pkgs.qemu.override {
              minimal = true;
              hostCpuTargets = [ "arm-softmmu" ];
            }).overrideAttrs
              (old: {
                pname = "qemu-imx6ull";
                # The network of the U-Boot checks; a minimal build leaves it out.
                buildInputs = old.buildInputs ++ [ pkgs.libslirp ];
                patches = (old.patches or [ ]) ++ [
                  ./nix/qemu-imx6ull.patch
                  ./nix/qemu-imx6ull-devices.patch
                ];
              });
        in
        {
          default = pkgs.mkShellNoCC {
            packages = [
              pkgs.clang-tools
              pkgs.cocogitto
              pkgs.curl
              pkgs.dnsmasq
              pkgs.gcc-arm-embedded
              pkgs.gnumake
              pkgs.jq
              pkgs.just
              pkgs.just-lsp
              pkgs.nixfmt
              pkgs.openocd
              pkgs.qemu
              pkgs.shellcheck
              pkgs.shfmt
              pkgs.tombi
              pkgs.tio
              pkgs.treefmt
              pkgs.typos
              pkgs.ubootTools
              pkgs.uuu
            ];
          };

          # Building Linux also needs a host compiler and OpenSSL headers. The Linux
          # labs add the tools for root file systems, card images and QEMU, and the
          # debug labs those for tracing and debugging.
          kernel = pkgs.mkShell {
            packages = [
              pkgs.bc
              pkgs.bison
              pkgs.bpftools
              pkgs.cpio
              pkgs.curl
              pkgs.dtc
              pkgs.e2fsprogs
              pkgs.fakeroot
              pkgs.flamegraph
              pkgs.flex
              pkgs.gcc-arm-embedded
              pkgs.gdb
              pkgs.gnumake
              pkgs.mtools
              pkgs.ncurses
              pkgs.pahole
              pkgs.perl
              pkgs.pkg-config
              pkgs.python3
              pkgs.sparse
              pkgs.ubootTools
              pkgs.unfs3
              pkgs.util-linux
              pkgs.xz
              qemu-imx6ull
            ];
            # elfutils and zlib are for the host tools that read BTF and for objtool.
            buildInputs = [
              pkgs.elfutils
              pkgs.openssl
              pkgs.zlib
            ];
            # The compiler for userspace programs. These are variables rather than
            # packages, so that no setup hook makes it the CC of host tools.
            USER_CROSS_COMPILE = "${cross.buildPackages.gcc}/bin/armv7l-unknown-linux-gnueabihf-";
            USER_STATIC_LIBC = "${cross.glibc.static}/lib";
            # The libraries that perf and the eBPF programs link with.
            USER_LIBELF_CFLAGS = "-I${userElfutils.dev}/include -I${cross.zlib.dev}/include";
            USER_LIBELF_LDFLAGS = "-L${userElfutils.out}/lib -L${cross.zlib.static}/lib";
            # The compiler for eBPF, without the wrapper's flags for this host.
            BPF_CLANG = "${pkgs.llvmPackages.clang-unwrapped}/bin/clang";
            # What the x86 lab needs.
            X86_BUSYBOX = "${pkgs.pkgsStatic.busybox}/bin/busybox";
            QEMU_X86 = "${pkgs.qemu}/bin/qemu-system-x86_64";
          };

          # Building U-Boot needs a host compiler, GnuTLS and OpenSSL headers.
          u-boot = pkgs.mkShell {
            packages = [
              pkgs.bc
              pkgs.bison
              pkgs.curl
              pkgs.dtc
              pkgs.flex
              pkgs.gcc-arm-embedded
              pkgs.gnumake
              pkgs.mtools
              pkgs.openssl
              pkgs.perl
              pkgs.python3
              pkgs.util-linux
              qemu-imx6ull
            ];
            buildInputs = [
              pkgs.gnutls
              pkgs.openssl
            ];
          };
        }
      );
    };
}

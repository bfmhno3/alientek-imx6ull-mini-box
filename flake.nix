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
          # The i.MX6UL board of QEMU, with memory behind the registers it does not
          # model. Unpatched, mainline U-Boot faults on them.
          qemu-imx6ull =
            (pkgs.qemu.override {
              minimal = true;
              hostCpuTargets = [ "arm-softmmu" ];
            }).overrideAttrs
              (old: {
                pname = "qemu-imx6ull";
                # The network of the U-Boot checks; a minimal build leaves it out.
                buildInputs = old.buildInputs ++ [ pkgs.libslirp ];
                patches = (old.patches or [ ]) ++ [ ./nix/qemu-imx6ull.patch ];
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

          # Building Linux also needs a host compiler and OpenSSL headers.
          kernel = pkgs.mkShell {
            packages = [
              pkgs.bc
              pkgs.bison
              pkgs.curl
              pkgs.flex
              pkgs.gcc-arm-embedded
              pkgs.gnumake
              pkgs.perl
              pkgs.xz
            ];
            buildInputs = [ pkgs.openssl ];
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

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
      devShells = forEachSystem (pkgs: {
        default = pkgs.mkShellNoCC {
          packages = [
            pkgs.clang-tools
            pkgs.cocogitto
            pkgs.curl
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
      });
    };
}

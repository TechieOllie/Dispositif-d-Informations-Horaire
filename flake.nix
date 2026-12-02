{
  description = "ESP-IDF firmware";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    # ESP-IDF itself, its Xtensa/RISC-V toolchains and a Python env with
    # idf.py's dependencies (esptool, idf-component-manager...), packaged so
    # nothing is installed into ~/.espressif.
    nixpkgs-esp-dev.url = "github:mirrexagon/nixpkgs-esp-dev";
  };

  outputs =
    { nixpkgs, nixpkgs-esp-dev, ... }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
        "aarch64-darwin"
      ];
      forAllSystems =
        f:
        nixpkgs.lib.genAttrs systems (
          system: f nixpkgs.legacyPackages.${system} nixpkgs-esp-dev.packages.${system}
        );
    in
    {
      devShells = forAllSystems (
        pkgs: esp: {
          default = pkgs.mkShell {
            packages = [
              # idf.py, IDF_PATH, the Xtensa and RISC-V toolchains, GDB and
              # OpenOCD. The full set (not esp-idf-xtensa) because the ESP-IDF
              # VS Code extension refuses a setup missing any default tool.
              esp.esp-idf-full
              pkgs.clang-tools # clangd
              pkgs.tio # serial monitor, when idf.py monitor's decoding isn't wanted
              pkgs.gh # GitHub CLI: branches from issues, pull requests
            ];
            shellHook = ''
              # nixpkgs-esp-dev's setup hook leaves OPENOCD_SCRIPTS ending in
              # "...scriptsexport" (a missing newline), so OpenOCD and the VS
              # Code extension can't find board/*.cfg. Drop the stray suffix.
              export OPENOCD_SCRIPTS="''${OPENOCD_SCRIPTS%export}"
            '';
          };
        }
      );
    };
}

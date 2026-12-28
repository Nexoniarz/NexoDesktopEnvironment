# SPDX-License-Identifier: Apache-2.0
{
  description = "NexoWM - the X11 window manager of the Nexo Desktop Environment";

  # "nixpkgs" resolves through the flake registry (this machine's nixpkgs);
  # flake.lock pins the exact revision.
  inputs.nixpkgs.url = "nixpkgs";

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in {
      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          nativeBuildInputs = with pkgs; [ cmake ninja pkg-config gettext ];
          buildInputs = with pkgs; [
            libxcb libxcb-util libxcb-keysyms libxcb-wm libxcb-cursor
            libxkbcommon cairo pango
          ];
          # For ctest: a display without a screen, and a Python that speaks X11.
          # The X server found first on PATH is used; set NEXOWM_TEST_XSERVER
          # to test against another one.
          packages = with pkgs; [
            xorg-server xrandr gdb (python3.withPackages (p: [ p.xlib p.pytest p.pytest-xdist ]))
          ];
        };
      });
    };
}

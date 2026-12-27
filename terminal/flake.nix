# SPDX-License-Identifier: Apache-2.0
{
  description = "The terminal of the Nexo Desktop Environment";

  inputs.nixpkgs.url = "nixpkgs";

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in {
      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          # NTK itself comes from its build tree, see README.md; this has the
          # libraries it links to.
          inputsFrom = [ pkgs.fltk_1_4 ];
          nativeBuildInputs = with pkgs; [ cmake ninja pkg-config gettext ];
          buildInputs = with pkgs; [ dbus libxcb libxi libpulseaudio xkeyboard-config libepoxy freetype fontconfig harfbuzz libpng zlib curl nlohmann_json ];
          # For ctest: a display without a screen, a bus of our own, and Python.
          packages = with pkgs; [
            xorg-server xrandr setxkbmap xkbcomp pulseaudio gdb
            (python3.withPackages (p: [ p.xlib p.pytest p.pytest-xdist p.jeepney ]))
          ];
        };
      });
    };
}

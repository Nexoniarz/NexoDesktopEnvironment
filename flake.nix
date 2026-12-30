# SPDX-License-Identifier: Apache-2.0
{
  description = "The Nexo Desktop Environment";

  inputs.nixpkgs.url = "nixpkgs";

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in {
      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          # Or the compiler gets -O2 behind our back, also where building has to be fast;
          # CMakePresets.json asks for _FORTIFY_SOURCE itself.
          hardeningDisable = [ "fortify" ];
          # NTK itself comes from its build tree, see README.md; this has the
          # libraries it links to.
          inputsFrom = [ pkgs.fltk_1_4 ];
          nativeBuildInputs = with pkgs; [ cmake ninja pkg-config gettext ccache mold ];
          buildInputs = with pkgs; [
            dbus libxcb libxi libpulseaudio xkeyboard-config curl nlohmann_json vulkan-loader vulkan-headers
            # the window manager and the compositor
            libxcb-util libxcb-keysyms libxcb-wm libxcb-cursor libxkbcommon cairo pango
            # the terminal
            libepoxy freetype fontconfig harfbuzz libpng zlib
            # the picture viewer
            libwebp libtiff libavif
            # the calculator
            mpdecimal
            # the login manager
            linux-pam
          ];
          # For ctest: a display without a screen, a bus of our own, and Python.
          packages = with pkgs; [
            xorg-server bubblewrap xrandr xinput setxkbmap xkbcomp pulseaudio gdb
            (python3.withPackages (p: [ p.xlib p.pytest p.pytest-xdist p.jeepney ]))
          ];
          # For tests with several monitors, see tests/monitors_server.sh.
          NDE_MONITORS_DRIVER = pkgs.callPackage ./tests/dummy-driver.nix { };
        };
      });
    };
}

# SPDX-License-Identifier: Apache-2.0
{
  description = "The Nexo Desktop Environment";

  inputs.nixpkgs.url = "nixpkgs";
  inputs.novatoolkit = {
    url = "github:Nexoniarz/novatoolkit";
    flake = false;
  };

  outputs = { self, nixpkgs, novatoolkit }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
      packageFor = pkgs: pkgs.callPackage ./nix/package.nix {
        ntk = pkgs.callPackage ./nix/ntk.nix { src = novatoolkit; };
      };
    in {
      packages = forAllSystems (pkgs: { default = packageFor pkgs; });
      # services.xserver.desktopManager.nde.enable = true;
      # services.displayManager.nexo-login.enable = true;
      nixosModules.default.imports = [ (import ./nix/module.nix packageFor) (import ./nix/login.nix packageFor) ];
      # A whole computer that logs in, in a virtual machine: nix flake check
      checks = forAllSystems (pkgs: {
        session = pkgs.testers.runNixOSTest (import ./nix/test.nix self.nixosModules.default);
      });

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
            dbus libxcb libxi libxcursor libxfixes udev libpulseaudio xkeyboard-config curl nlohmann_json vulkan-loader vulkan-headers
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
            # the settings, for passwords
            libxcrypt
          ];
          # For ctest: a display without a screen, a bus of our own, and Python.
          packages = with pkgs; [
            xorg-server bubblewrap xdpyinfo xrandr xinput setxkbmap xkbcomp pulseaudio gdb
            (python3.withPackages (p: [ p.xlib p.pytest p.pytest-xdist p.jeepney ]))
          ];
          # For tests with several monitors, see tests/monitors_server.sh.
          NDE_MONITORS_DRIVER = pkgs.callPackage ./tests/dummy-driver.nix { };
        };
      });
    };
}

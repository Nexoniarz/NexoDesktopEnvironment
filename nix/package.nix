# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
{ stdenv, lib, cmake, ninja, pkg-config, gettext, ntk
, dbus, libxcb, libxi, libxcursor, libxfixes, udev, libpulseaudio, xkeyboard-config, curl, nlohmann_json, vulkan-loader, vulkan-headers
, libxcb-util, libxcb-keysyms, libxcb-wm, libxcb-cursor, libxkbcommon, cairo, pango
, libepoxy, freetype, fontconfig, harfbuzz, libpng, zlib
, libwebp, libtiff, libavif, mpdecimal, linux-pam, libxcrypt }:

stdenv.mkDerivation {
  pname = "nexo-desktop-environment";
  version = lib.head (builtins.match ".*set\\(NDE_VERSION \"([0-9.]+)\"\\).*" (builtins.readFile ../CMakeLists.txt));

  # Not the folder of the build, which may be there and is large.
  src = lib.cleanSourceWith {
    src = ../.;
    filter = path: _: !(lib.elem (baseNameOf path) [ "build" ".git" ".cache" "nix" "flake.nix" "flake.lock" "__pycache__" ]);
  };

  nativeBuildInputs = [ cmake ninja pkg-config gettext ];
  buildInputs = [
    ntk dbus libxcb libxi libxcursor libxfixes udev libpulseaudio xkeyboard-config curl nlohmann_json vulkan-loader vulkan-headers
    libxcb-util libxcb-keysyms libxcb-wm libxcb-cursor libxkbcommon cairo pango
    libepoxy freetype fontconfig harfbuzz libpng zlib
    libwebp libtiff libavif mpdecimal linux-pam libxcrypt
  ];

  cmakeFlags = [
    # They need an X server, a bus and user namespaces: `ctest` in the development shell.
    (lib.cmakeBool "BUILD_TESTING" false)
    # Warnings of a newer compiler are for those who work on it.
    (lib.cmakeBool "NDE_WERROR" false)
    (lib.cmakeFeature "CMAKE_INSTALL_SYSCONFDIR" "/etc")
  ];

  passthru.providedSessions = [ "nde" "nexowm" ];

  meta = {
    description = "The Nexo Desktop Environment, for X11";
    homepage = "https://github.com/Nexoniarz/NexoDesktopEnvironment";
    license = lib.licenses.asl20;
    platforms = lib.platforms.linux;
    mainProgram = "nexo-session";
  };
}

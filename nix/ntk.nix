# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
#
# NovaToolkit, as a static library that NDE's programs are linked with.
{ stdenv, lib, cmake, ninja, pkg-config, wayland-scanner, fltk_1_4, dbus, libxi, vulkan-headers, src }:

stdenv.mkDerivation {
  pname = "novatoolkit";
  version = src.shortRev or "local";
  inherit src;

  nativeBuildInputs = [ cmake ninja pkg-config wayland-scanner ];
  # It is a fork of FLTK, and needs the same libraries; so do programs that link it.
  buildInputs = fltk_1_4.buildInputs;
  propagatedBuildInputs = fltk_1_4.propagatedBuildInputs ++ [ dbus libxi vulkan-headers ];

  cmakeFlags = [
    (lib.cmakeBool "NTK_BUILD_TEST" false)
    (lib.cmakeBool "NTK_BUILD_HTML_DOCS" false)
    (lib.cmakeBool "NTK_BUILD_PDF_DOCS" false)
  ];

  meta = {
    description = "Small, complete, cross-platform GUI toolkit";
    homepage = "https://github.com/Nexoniarz/novatoolkit";
    license = lib.licenses.lgpl2Only;  # with exceptions that allow static linking
    platforms = lib.platforms.linux;
  };
}

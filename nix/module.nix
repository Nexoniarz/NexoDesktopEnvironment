# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
#
# The desktop as a session for any display manager.
packageFor:
{ config, lib, pkgs, ... }:

let
  cfg = config.services.xserver.desktopManager.nde;
in
{
  options.services.xserver.desktopManager.nde = {
    enable = lib.mkEnableOption "the Nexo Desktop Environment";
    package = lib.mkOption {
      type = lib.types.package;
      default = packageFor pkgs;
      defaultText = lib.literalMD "the package of NDE's flake";
      description = "The package to use.";
    };
  };

  config = lib.mkIf cfg.enable {
    services.xserver.enable = true;
    services.displayManager.sessionPackages = [ cfg.package ];
    environment.systemPackages = [
      cfg.package
      pkgs.setxkbmap              # the layout of the keyboard
      pkgs.xdg-utils              # xdg-open, for addresses
      pkgs.xdg-user-dirs          # where the pictures are
      pkgs.libarchive             # bsdtar, for archives in nexo-files
      pkgs.squashfsTools          # unsquashfs, for the names and pictures of AppImages
      pkgs.adwaita-icon-theme     # until another one is chosen
      pkgs.hicolor-icon-theme
    ];
    environment.pathsToLink = [ "/share/xsessions" "/share/xdg-desktop-portal" ];

    # Programs with Qt take the desktop's colours through qt5ct and qt6ct.
    qt.enable = lib.mkDefault true;
    qt.platformTheme = lib.mkDefault "qt5ct";

    # The services that the bus starts: the settings and the portal.
    services.dbus.packages = [ cfg.package ];
    xdg.portal = {
      enable = true;
      extraPortals = [ cfg.package pkgs.xdg-desktop-portal-gtk ];
      configPackages = [ cfg.package ];
    };

    # Without rules of its own the locked screen would not lock: nobody could get in again.
    security.pam.services.nexo-lock = { };

    security.polkit.enable = true;                   # with nexo-polkit-agent
    services.gvfs.enable = lib.mkDefault true;       # drives on the network, and the trash
    services.udisks2.enable = lib.mkDefault true;    # sticks and disks
    services.upower.enable = lib.mkDefault true;     # batteries
    services.udev.packages = [ cfg.package ];        # and those behind a Logi Bolt receiver
    # Where browsers and others keep passwords; NDE has nothing of its own for it.
    services.gnome.gnome-keyring.enable = lib.mkDefault true;
    # Or the passwords in it would stay locked with the old one.
    security.pam.services.passwd.enableGnomeKeyring = config.services.gnome.gnome-keyring.enable;
    services.accounts-daemon.enable = lib.mkDefault true;  # the names and pictures of people, and new ones
  };
}

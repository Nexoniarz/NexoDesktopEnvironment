# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
#
# NexoLogin as the display manager. It starts every session of the system.
packageFor:
{ config, lib, pkgs, ... }:

let
  cfg = config.services.displayManager.nexo-login;
  dm = config.services.displayManager;
  x = config.services.xserver;
  greeter = "nexo-greeter";
  security = "${config.security.pam.package}/lib/security";

  settings = lib.filterAttrs (_: value: value != null) ({
    Server = x.displayManager.xserverBin;
    # Without a number of a display: each server finds a free one, as several people may be logged in.
    ServerArguments = toString (lib.filter (arg: !(lib.hasPrefix ":" arg)) x.displayManager.xserverArgs ++ [ "-background none" "-noreset" ]);
    Terminal = 7;
    GreeterUser = greeter;
    SessionFolders = "${dm.sessionData.desktops}/share/xsessions";
    SessionWrapper = dm.sessionData.wrapper;
    Session = dm.defaultSession;
    AutoLogin = if dm.autoLogin.enable then dm.autoLogin.user else null;
    # Above are the users that build packages.
    LeastUserId = 1000;
    MostUserId = 29999;
    Path = "${cfg.package}/bin:/run/wrappers/bin:/run/current-system/sw/bin";
  } // cfg.settings);
in
{
  options.services.displayManager.nexo-login = {
    enable = lib.mkEnableOption "NexoLogin, the login manager of the Nexo Desktop Environment";
    package = lib.mkOption {
      type = lib.types.package;
      default = packageFor pkgs;
      defaultText = lib.literalMD "the package of NDE's flake";
      description = "The package to use.";
    };
    settings = lib.mkOption {
      type = with lib.types; attrsOf (nullOr (oneOf [ int str path ]));
      default = { };
      example = { HiddenUsers = "guest"; };
      description = "Lines for its login.conf, over those that come from other options.";
    };
  };

  config = lib.mkIf cfg.enable {
    services.xserver.enable = true;
    # The module of the X server takes LightDM when no other one of its own list is on.
    services.xserver.displayManager.lightdm.enable = false;

    environment.etc."nexo/login.conf".text =
      lib.concatStrings (lib.mapAttrsToList (name: value: "${name}=${toString value}\n") settings);

    users.users.${greeter} = {
      isSystemUser = true;
      group = greeter;
      home = "/var/lib/${greeter}";
      createHome = true;
      description = "NexoLogin's login screen";
    };
    users.groups.${greeter} = { };

    security.pam.services = {
      nexo-login = {
        startSession = true;
        setLoginUid = true;
        # The password of the login opens it.
        enableGnomeKeyring = config.services.gnome.gnome-keyring.enable;
      };
      nexo-login-auto.text = ''
        auth     required ${security}/pam_permit.so
        account  include  nexo-login
        password required ${security}/pam_deny.so
        session  include  nexo-login
      '';
      nexo-login-greeter.text = ''
        auth     required ${security}/pam_permit.so
        account  required ${security}/pam_permit.so
        password required ${security}/pam_deny.so
        session  required ${security}/pam_env.so conffile=/etc/pam/environment readenv=0
        session  optional ${config.systemd.package}/lib/security/pam_systemd.so
      '';
    };

    services.displayManager.generic = {
      enable = true;
      execCmd = "exec ${cfg.package}/sbin/nexo-login";
      environment.XDG_DATA_DIRS = "/run/current-system/sw/share";
    };
    systemd.services.display-manager = {
      after = [ "systemd-user-sessions.service" "systemd-logind.service" "user.slice" "getty@tty${toString settings.Terminal}.service" "plymouth-quit.service" ];
      conflicts = [ "getty@tty${toString settings.Terminal}.service" ];
      requires = [ "user.slice" ];
      # The splash screen holds the graphics card until it ends.
      wants = lib.optional config.boot.plymouth.enable "plymouth-quit.service";
      restartIfChanged = false;  # it would end everybody's session
      serviceConfig.KillMode = "mixed";
    };
  };
}

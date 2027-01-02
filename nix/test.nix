# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
#
# Whether the module gives a computer that comes up with the desktop.
module:
{
  name = "nde-session";

  nodes = let
    common = { pkgs, ... }: {
      imports = [ module ];
      services.xserver.desktopManager.nde.enable = true;
      services.displayManager.nexo-login.enable = true;
      services.displayManager.defaultSession = "nde";
      users.users.alice = { isNormalUser = true; description = "Alice"; password = "secret"; };
      users.users.bob = { isNormalUser = true; description = "Bob"; password = "hunter"; };
      environment.systemPackages = [ pkgs.xdotool ];
      boot.plymouth.enable = true;
      virtualisation.memorySize = 2048;
    };
  in {
    machine.imports = [ common ];
    automatic = {
      imports = [ common ];
      services.displayManager.autoLogin = { enable = true; user = "alice"; };
    };
  };

  testScript = ''
    def as_alice(command):
        # Only root may look around where the cookies are.
        cookie = machine.succeed("find /run/nexo-login -maxdepth 1 -name 'auth-*' -user alice").strip()
        return (f"su - alice -c 'DISPLAY=:0 XAUTHORITY={cookie} XDG_RUNTIME_DIR=/run/user/1000 "
                f"DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus {command}'")

    start_all()
    with subtest("It logs in by itself"):
        automatic.wait_until_succeeds("pgrep -u alice -f nexo-taskbar", timeout=180)
        automatic.shutdown()

    machine.wait_for_unit("display-manager.service")
    machine.wait_until_succeeds("pgrep -u nexo-greeter -f nexo-greeter", timeout=120)
    machine.sleep(6)
    machine.screenshot("login")

    with subtest("Only the right password lets in"):
        machine.send_key("ret")  # Alice is the first one
        machine.sleep(2)
        machine.send_chars("wrong\n")
        machine.sleep(5)
        machine.screenshot("refused")
        machine.fail("pgrep -u alice -f nexo-session")
        machine.send_chars("secret\n")
        machine.wait_until_succeeds("pgrep -u alice -f nexo-session", timeout=60)

    with subtest("The password has opened the keyring"):
        machine.wait_until_succeeds("pgrep -u alice -f gnome-keyring-daemon", timeout=30)

    with subtest("logind knows the session"):
        session = machine.succeed("loginctl list-sessions --no-legend | grep alice | grep seat0 | awk '{print $1}'").split()[0]
        machine.succeed(f"loginctl show-session {session} | grep -x Type=x11")
        machine.succeed(f"loginctl show-session {session} | grep -x Active=yes")
        machine.fail("pgrep -u nexo-greeter -f nexo-greeter")

    for program in ["nexo-session", "nexowm", "nexo-taskbar", "nexo-desktop", "nexo-notify", "nexo-polkit-agent", "nexo-lock-watch"]:
        machine.wait_until_succeeds(f"pgrep -u alice -f {program}", timeout=120)
    machine.sleep(6)
    machine.screenshot("desktop")

    with subtest("The bus starts the settings and the portal"):
        machine.succeed(as_alice("busctl --user introspect org.nexodesktop.Settings /org/nexodesktop/Settings"))
        machine.succeed(as_alice("busctl --user introspect org.freedesktop.impl.portal.desktop.nde /org/freedesktop/portal/desktop"))

    with subtest("Its programs start"):
        for program, name in [("nexo-files", "nexo-files"), ("nexo-terminal", "nexo-terminal"), ("nexo-screenshot", "nexo-screenshot")]:
            machine.succeed(as_alice(f"{program} >/dev/null 2>&1 &"))
            machine.wait_until_succeeds(as_alice(f"xdotool search --onlyvisible --class {name}"), timeout=60)
        machine.sleep(2)
        machine.screenshot("programs")

    with subtest("The screen locks, and opens with the password"):
        machine.succeed(as_alice("nexo-lock >/dev/null 2>&1 &"))
        machine.wait_until_succeeds("pgrep -u alice -x nexo-lock", timeout=30)
        machine.sleep(3)
        machine.screenshot("locked")
        machine.send_key("ret")
        machine.sleep(2)
        machine.send_chars("wrong\n")
        machine.sleep(4)
        machine.succeed("pgrep -u alice -x nexo-lock")
        machine.send_chars("secret\n")
        machine.wait_until_fails("pgrep -u alice -x nexo-lock", timeout=30)

    def terminal():
        return machine.succeed("cat /sys/class/tty/tty0/active").strip()

    with subtest("Somebody else logs in beside her"):
        assert terminal() == "tty7", terminal()
        alice = machine.succeed("pgrep -u alice -x nexo-session").strip()
        machine.succeed(as_alice("nexo-lock --switch-user >/dev/null 2>&1 &"))
        machine.wait_until_succeeds("pgrep -u nexo-greeter -f nexo-greeter", timeout=60)
        machine.sleep(6)
        machine.screenshot("another")
        assert terminal() == "tty8", terminal()
        machine.send_key("right")
        machine.send_key("ret")
        machine.sleep(2)
        machine.send_chars("hunter\n")
        machine.wait_until_succeeds("pgrep -u bob -x nexo-taskbar", timeout=60)
        machine.sleep(4)
        machine.screenshot("bob")
        assert machine.succeed("pgrep -u alice -x nexo-session").strip() == alice
        machine.succeed("pgrep -u alice -x nexo-lock")
        machine.succeed("loginctl list-sessions --no-legend | grep bob | grep -w tty8")

    with subtest("Alice comes back to her session, and past the lock"):
        machine.succeed("pkill -u bob -x nexo-session")
        machine.wait_until_succeeds("pgrep -u nexo-greeter -f nexo-greeter", timeout=60)
        machine.sleep(6)
        machine.send_key("left")
        machine.send_key("ret")
        machine.sleep(2)
        machine.send_chars("secret\n")
        machine.wait_until_fails("pgrep -u alice -x nexo-lock", timeout=30)
        machine.wait_until_fails("pgrep -u nexo-greeter -f nexo-greeter", timeout=30)
        machine.sleep(3)
        machine.screenshot("back")
        assert terminal() == "tty7", terminal()
        assert machine.succeed("pgrep -u alice -x nexo-session").strip() == alice

    with subtest("Accounts can be changed"):
        machine.succeed("""su - alice -c 'printf "secret\\nbetter one\\nbetter one\\n" | passwd'""")
        service = "org.freedesktop.Accounts /org/freedesktop/Accounts org.freedesktop.Accounts"
        machine.succeed(f"busctl call {service} CreateUser ssi carol 'Carol Lis' 0")
        machine.succeed("getent passwd carol | grep 'Carol Lis'")
        machine.succeed(as_alice("nexo-settings --page=accounts >/dev/null 2>&1 &"))
        machine.wait_until_succeeds(as_alice("xdotool search --onlyvisible --class nexo-settings"), timeout=60)
        machine.sleep(3)
        machine.screenshot("accounts")

    with subtest("After the session the login screen is back"):
        machine.succeed("pkill -u alice -x nexo-session")
        machine.wait_until_succeeds("pgrep -u nexo-greeter -f nexo-greeter", timeout=60)
        machine.fail("pgrep -u alice -f nexo-taskbar")
  '';
}

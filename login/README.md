# NexoLogin

The login manager and the locked screen of the Nexo Desktop Environment. Made by Nexoniarz.

- Everybody with their picture, beside each other on a ground of one colour; then the password.
  Each user's own colours, as they have set them in the settings.
- Whatever PAM asks: passwords, codes of a second factor, a new password when the old one has expired.
- The session to start ("Sign-in options"), remembered for each user.
- Several people at the same time: "Switch user" on the locked screen and in the desktop's menu shows another login screen,
  while the programs of the first one go on. Who logs in again there comes back to them, and past the lock.
- Sleep, restart and shut down, as far as the system allows it.
- High contrast and larger texts, before anybody is in.
- Before both there is the time over a picture: the wallpaper of the last one who was here, or another (settings,
  *Lock screen*). A key or a click opens it, and the picture is blurred behind the rest. The login screen gets a
  copy of it (PNG or JPEG, at most 24 MB), read as its owner, unless they don't want it to be seen there.
- `nexo-lock` locks the screen: the time, then the password. `nexo-lock-watch` runs with
  the desktop and locks when nobody has been there for a while, before sleeping, and when the system
  asks for it (`loginctl lock-session`). It also lets the computer sleep by itself. The times are set in the settings.

It needs X11, and works with XPrism, XLibre and X.Org. There is no Wayland version.

## How it is kept safe

- `nexo-login` runs as root and has no graphics. The login screen runs as a user of its own without
  any rights, on an X server of its own; it can pass on a name and answers, and choose a session from
  a list, but it can't say that somebody is in.
- root can't log in. A session gets a new X server, a cookie for that user alone, and an environment
  that has nothing of the login manager's.
- Pictures and settings are read from the home folders as the user they belong to, with limits for
  size and time.
- Sessions ask for another login screen through a socket. Only people who are logged in are heard there, only
  from the terminal that is on the screen, and there is never more than one login screen that waits.
- The locked screen covers everything with one process and asks with others: if those crash, it stays
  covered, and there is a new window. Without rules in PAM it doesn't lock, as nobody could get in again.

What it can't do: Ctrl+Alt+F1 leads to another console, where somebody else may log in, or you are
logged in already. Whoever can switch off the X server's keys (`DontVTSwitch` in `xorg.conf`) should.

## Setting it up

It isn't made to be tried on a computer that has no other way in: keep a console open the first time.

1. A user for the login screen: `useradd --system --shell /sbin/nologin --create-home nexo-greeter`.
2. Rules for PAM, as `/etc/pam.d/nexo-login`, `nexo-login-greeter`, `nexo-lock` and, for `AutoLogin`,
   `nexo-login-auto`. `share/nexo-login/pam.d` has examples for Arch; other systems name the shared
   rules differently.
3. `share/nexo-login/login.conf` to `/etc/nexo/login.conf`, where something is to be different.
4. `share/nexo-login/nexo-login.service` to `/etc/systemd/system`, and
   `systemctl disable` the login manager in use, `systemctl enable nexo-login`.

On NixOS `services.displayManager.nexo-login.enable = true;` does all of it, see the [README](../README.md) above.

## Building

With the whole desktop, see the [README](../README.md) above. Give `-DCMAKE_INSTALL_SYSCONFDIR=/etc` when it is to be
installed, for its `login.conf`.

`tests/run-isolated.sh` gives the tests users, passwords and rules for PAM of their own in Linux namespaces;
nothing of the computer is changed. It needs a range for you in `/etc/subuid` and `/etc/subgid`.

There the part for logind (`pam_systemd`, the seat and the terminal) is a stand-in; the real one is tested in the virtual
machine of `nix flake check`.

## License

Apache-2.0; see `LICENSE`.

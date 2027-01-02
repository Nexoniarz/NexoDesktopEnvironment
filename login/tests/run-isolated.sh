#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
#
# run-isolated.sh COMMAND...: runs it as "root" of namespaces of its own, with
# other users, passwords and rules for PAM. Nothing of the computer is changed.
# Needs a range in /etc/subuid and /etc/subgid; ends with 77 without one.
set -euo pipefail

if [ "${NEXO_ISOLATED:-}" != yes ]; then
  isolate=(unshare --user --map-root-user --map-auto --mount --net --ipc --uts --pid --fork --kill-child --mount-proc)
  if ! "${isolate[@]}" true; then
    echo "run-isolated.sh: SKIPPED: this system doesn't let us have namespaces with several users" >&2
    exit 77
  fi
  exec env NEXO_ISOLATED=yes "${isolate[@]}" "$BASH" "$0" "$@"
fi

here=$(cd "$(dirname "$0")" && pwd)
pam_lib=$(ldd "$NEXO_LOGIN_BUILD/nexo-login" | awk '$1 ~ /^libpam\.so/ { print $3 }')
pam_root=$(dirname "$(dirname "$(readlink -f "$pam_lib")")")
system=$(readlink -f /run/current-system 2>/dev/null || true)  # NixOS has its programs there
fonts=$(readlink -f /etc/fonts)
time_zone=$(readlink -f /etc/localtime || true)
shell=$(command -v bash)

mount --make-rprivate /
etc=$(mktemp -d)
mount -t tmpfs -o mode=755 tmpfs "$etc"
mkdir "$etc/pam.d" "$etc/fonts"
mount --bind "$fonts" "$etc/fonts"
[ -z "$time_zone" ] || cp "$time_zone" "$etc/localtime"
printf 'passwd: files\ngroup: files\nshadow: files\n' > "$etc/nsswitch.conf"
printf 'export FROM_PROFILE=yes\n' > "$etc/profile"
: > "$etc/login.defs"
: > "$etc/environment"
cat > "$etc/passwd" <<END
root:x:0:0:root:/root:$shell
anna:x:1000:1000:Anna Nowak,Room 1:/run/home/anna:$shell
jan:x:1001:1001::/run/home/jan:$shell
old:x:1002:1002:Expired:/run/home/old:$shell
hidden:x:1003:1003:Hidden:/run/home/hidden:$shell
robot:x:1004:1004:Robot:/run/home/robot:/sbin/nologin
greeter:x:990:990::/run/home/greeter:/sbin/nologin
END
printf 'root:x:0:\nanna:x:1000:\njan:x:1001:\nold:x:1002:\nhidden:x:1003:\nrobot:x:1004:\ngreeter:x:990:\nsound:x:991:anna\nfrompam:x:992:\n' > "$etc/group"
# The password of everybody is "right one"; the one of "old" has to be changed.
# shellcheck disable=SC2016
hash='$6$testsalt$v13Fwcb9p8WnjWCRwiYjhbD5djilMkXIOPi7LZuVYO3N0l0vyCgoaJEsGvDpKdnohXZkkqC8iHxgJ9Wahwo2s/'
for name in root anna jan hidden robot; do echo "$name:$hash:20000:0:99999:7:::"; done > "$etc/shadow"
echo "old:$hash:0:0:99999:7:::" >> "$etc/shadow"
echo 'greeter:!:20000:0:99999:7:::' >> "$etc/shadow"
chmod 600 "$etc/shadow"
modules=$pam_root/lib/security
[ -d "$modules" ] || modules=$(dirname "$pam_lib")/security
cat > "$etc/pam.d/nexo-login" <<END
auth     required $modules/pam_unix.so nodelay
auth     optional $modules/pam_group.so
account  required $modules/pam_unix.so
password required $modules/pam_unix.so sha512
session  required $modules/pam_unix.so
END
sed "s,^auth .*pam_unix.*,auth required $modules/pam_permit.so," "$etc/pam.d/nexo-login" > "$etc/pam.d/nexo-login-auto"
cp "$etc/pam.d/nexo-login-auto" "$etc/pam.d/nexo-login-greeter"
grep -E '^(auth|account)' "$etc/pam.d/nexo-login" | grep -v pam_group > "$etc/pam.d/nexo-lock"
printf 'auth required %s/pam_deny.so\naccount required %s/pam_deny.so\n' "$modules" "$modules" > "$etc/pam.d/other"
mkdir "$etc/security"
printf 'nexo-login;*;*;Al0000-2400;frompam\n' > "$etc/security/group.conf"
# Where PAM's settings are part of its package, this one is read there.
[ ! -e "$pam_root/etc/security/group.conf" ] || mount --bind "$etc/security/group.conf" "$pam_root/etc/security/group.conf"
mount --rbind "$etc" /etc

# What is in /run is gone from here on.
[ -z "$system" ] || PATH=$PATH:$system/sw/bin
PATH=$(printf %s "$PATH" | tr : "\n" | grep -v "^/run/" | paste -sd :)
hash -r
mount -t tmpfs -o mode=755 tmpfs /run
if [ -n "$system" ]; then ln -s "$system" /run/current-system; fi
mkdir -p /run/wrappers/bin /run/home /run/programs
# The locked screen runs as its user, and only this may look at the passwords.
checker=$(find "$pam_root" /sbin /usr/sbin -name unix_chkpwd -type f 2>/dev/null | head -n 1 || true)
[ -z "$checker" ] || install -m 4755 "$checker" /run/wrappers/bin/unix_chkpwd
for name in anna jan old hidden robot greeter; do install -d -m 700 -o "$name" -g "$name" "/run/home/$name"; done
# Other users can't look into the folder that these come from.
install -m 755 "$NEXO_LOGIN_BUILD"/nexo-{login,greeter,lock,lock-watch,login-session} "$NEXOWM" "$NEXO_SCREENSAVER" /run/programs/
cp "$here/../data/greeter-wm.conf" /run/programs/
# The locks and sockets of X servers are in here.
mount -t tmpfs -o mode=1777 tmpfs /tmp
install -d -m 1777 /tmp/.X11-unix
export HOME=/run/home TMPDIR=/tmp PATH=/run/programs:$PATH
unset XAUTHORITY DISPLAY WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS XDG_RUNTIME_DIR XDG_SESSION_ID XDG_CONFIG_HOME XDG_DATA_HOME XDG_STATE_HOME
# Not the computer's own: a test that shuts down must not find anybody.
export DBUS_SYSTEM_BUS_ADDRESS=unix:path=/run/no-bus
# What we were called from may have been in /tmp, and pytest goes back to where it was.
cd "$here"
exec "$@"

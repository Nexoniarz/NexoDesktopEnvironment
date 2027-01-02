#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
#
# monitors_server.sh :NUMBER -displayfd FD ...: stands in for Xvfb, with several
# monitors that can be scaled. It is a real X.Org server, so it is locked into a
# sandbox without the computer's consoles, graphics cards, input and network.
set -euo pipefail

number=$1 fd=$3
xorg=$(realpath "$(command -v Xorg)")
config=$(mktemp)
trap 'rm -f "$config"' EXIT
cat > "$config" <<CONFIG
Section "ServerFlags"
  Option "AutoAddDevices" "false"
  Option "AutoEnableDevices" "false"
  Option "AutoAddGPU" "false"
  Option "DontVTSwitch" "true"
EndSection
Section "Files"
  ModulePath "${NDE_MONITORS_DRIVER:?the driver for made-up monitors is needed}/lib/xorg/modules"
  ModulePath "${xorg%/bin/*}/lib/xorg/modules"
EndSection
Section "Device"
  Identifier "none"
  Driver "dummy"
  VideoRam 256000
EndSection
Section "Screen"
  Identifier "none"
  Device "none"
  DefaultDepth 24
EndSection
CONFIG

bwrap --unshare-all --die-with-parent --ro-bind / / --bind /tmp /tmp --tmpfs /run --proc /proc \
  --dev /dev --dev-bind /dev/null /dev/tty0 --dev-bind /dev/null /dev/tty7 \
  "$xorg" "$number" -displayfd "$fd" -config "$config" -logfile /run/x.log -nolisten tcp -noreset \
  vt7 -sharevts -novtswitch &
server=$!
trap 'kill "$server" 2>/dev/null || true' TERM INT
# A signal ends the first wait; the server has to be gone before its socket is reused.
wait "$server" || wait "$server" || true
rm -f "$config"

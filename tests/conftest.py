# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""An X server without a screen, a bus of its own, NexoWM and the program to test."""

import contextlib
import os
import random
import re
import resource
import shutil
import signal
import struct
import subprocess
import tempfile
import time
import zlib
from pathlib import Path

import pytest
from jeepney import DBusAddress, HeaderFields, MatchRule, MessageType, message_bus, new_method_call
from jeepney.io.blocking import open_dbus_connection
from Xlib import XK, X, display, error
from Xlib.ext import xtest

from clean_path import hide_installed_nde

hide_installed_nde()
XK.load_keysym_group("xf86")
TIMEOUT = 5
SCREEN = (1280, 800)
SUPPRESSIONS = Path(__file__).with_name("lsan-suppressions.txt")
SERVICE = DBusAddress("/org/freedesktop/Notifications", "org.freedesktop.Notifications",
                      "org.freedesktop.Notifications")


def wait_for(condition, what, timeout=TIMEOUT):
    end = time.monotonic() + timeout
    while True:
        value = condition()
        if value:
            return value
        assert time.monotonic() < end, f"timed out waiting for {what}"
        time.sleep(0.01)


class Desktop:
    def __init__(self, tmp_path, language="C", env=None, manager=True, screen=SCREEN):
        self.tmp_path = tmp_path
        self.screen = screen
        self.processes = []
        self.log_path = tmp_path / "log"
        self.log = open(self.log_path, "wb")
        # A socket's path has room for about 100 letters, and tmp_path can be longer.
        self.sockets = Path(tempfile.mkdtemp(prefix="nde-"))
        try:
            self.start_all(language, env, manager)
        except BaseException:
            self.end_all()
            raise

    def start_all(self, language, env, manager):
        tmp_path = self.tmp_path
        self.start_x()
        self.env = {**os.environ, "DISPLAY": self.display, "LC_ALL": language, "LANGUAGE": "",
                    "HOME": str(tmp_path), "XDG_CONFIG_HOME": str(tmp_path),
                    "XDG_DATA_HOME": str(tmp_path / ".local/share"),
                    "XDG_RUNTIME_DIR": str(tmp_path), "NTK_BACKEND": "x11", "NDE_NO_KERNEL_BATTERIES": "1",
                    "PATH": f"{os.environ['PATH']}:{Path(os.environ['NEXO_FILES']).parent}",  # which asks for files
                    "ASAN_OPTIONS": "detect_leaks=1",
                    "LSAN_OPTIONS": f"suppressions={SUPPRESSIONS}:print_suppressions=0",
                    **(env or {})}
        for name in ("WAYLAND_DISPLAY", "XAUTHORITY", "SESSION_MANAGER"):
            self.env.pop(name, None)
        address = f"unix:path={self.sockets}/bus"
        self.env["DBUS_SESSION_BUS_ADDRESS"] = address
        self.env["DBUS_SYSTEM_BUS_ADDRESS"] = address  # never the computer's own
        self.env.pop("XDG_SESSION_ID", None)
        self.env["PULSE_SERVER"] = f"unix:{self.sockets}/pulse-socket"  # nor its sound
        config = tmp_path / "bus.conf"  # nothing can be started through this bus
        config.write_text(f"""<busconfig><type>session</type><listen>{address}</listen>
            <policy context="default"><allow send_destination="*" eavesdrop="true"/>
            <allow eavesdrop="true"/><allow own="*"/></policy></busconfig>""", encoding="utf-8")
        self.start(["dbus-daemon", f"--config-file={config}", "--nofork"])
        wait_for((self.sockets / "bus").exists, "the bus")

        self.dpy = display.Display(self.display)
        # python-xlib registers RandR's errors without their base, in place of the core
        # ones: a BadValue would then end in an AttributeError.
        self.dpy.display.error_classes.update(error.xerror_class)
        self.dpy.set_error_handler(lambda *_: None)
        self.root = self.dpy.screen().root
        (tmp_path / "nexo").mkdir(exist_ok=True)
        (tmp_path / "nexo" / "nexowm.conf").write_text("[general]\nxorg-warning = no\n",
                                                         encoding="utf-8")
        if manager:
            self.start([os.environ["NEXOWM"]])
            wait_for(lambda: self.prop(self.root, "_NET_SUPPORTING_WM_CHECK"), "the window manager")
        self.program = None  # the one under test
        self.bus = open_dbus_connection(address)
        self.bus.send_and_get_reply(message_bus.AddMatch(
            MatchRule(type="signal", interface=SERVICE.interface)))
        self.signals = []

    def start_notify(self):
        self.program = self.start([os.environ["NEXO_NOTIFY"]])
        wait_for(self.has_owner, "nexo-notify")

    def start_settings(self):
        program = self.start([os.environ["NEXO_SETTINGSD"]])
        wait_for(lambda: self.setting("NightLight") is not None, "nexo-settingsd")
        return program

    def setting(self, name, value=None):
        """Reads a setting, or sets it with a value like ("b", True)."""
        address = DBusAddress("/org/nexodesktop/Settings", "org.nexodesktop.Settings",
                              "org.freedesktop.DBus.Properties")
        bus = open_dbus_connection(self.env["DBUS_SESSION_BUS_ADDRESS"])
        try:
            call = new_method_call(address, "Get", "ss", (address.bus_name, name)) \
                if value is None else \
                new_method_call(address, "Set", "ssv", (address.bus_name, name, value))
            reply = bus.send_and_get_reply(call, timeout=TIMEOUT)
        finally:
            bus.close()
        if reply.header.message_type == MessageType.error:
            return None
        return reply.body[0][1] if value is None else True

    def start_taskbar(self):
        self.program = self.start([os.environ["NEXO_TASKBAR"]])
        wait_for(lambda: self.prop(self.root, "_NET_WORKAREA")[3] < self.screen[1], "the taskbar")

    def start_desktop(self):
        """The wallpaper; the ground of the X server is black."""
        self.program = self.start([os.environ["NEXO_DESKTOP"]])
        wait_for(lambda: self.pixels(self.screen[0] - 1, 0, 1, 1) != {"000000"}, "the desktop")

    def start_x(self):
        binary = os.environ.get("NDE_TEST_XSERVER") or shutil.which("Xvfb")
        assert binary, "Xvfb is needed for these tests"
        for _ in range(10):  # a given number is locked, unlike one the server picks
            number = random.randrange(30000, 60000 - 6000)
            read_fd, write_fd = os.pipe()
            process = subprocess.Popen(
                [binary, f":{number}", "-displayfd", str(write_fd), "-screen", "0",
                 f"{self.screen[0]}x{self.screen[1]}x24", "-nolisten", "tcp"],
                pass_fds=[write_fd], stdout=self.log, stderr=self.log)
            os.close(write_fd)
            with os.fdopen(read_fd, encoding="ascii") as pipe:
                if pipe.readline().strip() == str(number):
                    self.processes.append(process)
                    self.display = f":{number}"
                    return
            process.wait(TIMEOUT)
        raise AssertionError("the X server did not start")

    def start(self, command):
        process = subprocess.Popen(
            command, env=self.env, stdout=self.log, stderr=self.log,
            preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_CORE, (0, 0)))
        self.processes.append(process)
        return process

    def output(self):
        return self.log_path.read_text(encoding="utf-8", errors="replace")

    # --- the bus -----------------------------------------------------------------

    def has_owner(self):
        reply = self.bus.send_and_get_reply(message_bus.NameHasOwner(SERVICE.bus_name))
        return reply.body[0]

    def call(self, method, signature=None, body=()):
        # Not send_and_get_reply(): it throws away signals that come before the answer.
        serial = next(self.bus.outgoing_serial)
        self.bus.send(new_method_call(SERVICE, method, signature, body), serial=serial)
        while True:
            message = self.receive(TIMEOUT)
            if message.header.fields.get(HeaderFields.reply_serial) == serial:
                return message

    def receive(self, timeout):
        message = self.bus.receive(timeout=timeout)
        if message.header.message_type == MessageType.signal:
            self.signals.append((message.header.fields[HeaderFields.member], message.body))
        return message

    def notify(self, title="Title", body="Body", actions=(), hints=None, timeout=0, replaces=0,
               app="Test", icon=""):
        flat = [text for pair in actions for text in pair]
        reply = self.call("Notify", "susssasa{sv}i",
                          (app, replaces, icon, title, body, flat, hints or {}, timeout))
        return reply.body[0]

    def signal(self, name, timeout=TIMEOUT):
        """The next signal with this name: its arguments."""
        end = time.monotonic() + timeout
        while True:
            for i, message in enumerate(self.signals):
                if message[0] == name:
                    return self.signals.pop(i)[1]
            left = end - time.monotonic()
            assert left > 0, f"no {name}; {self.signals}"
            self.receive(left)

    # --- the screen --------------------------------------------------------------

    def prop(self, window, name):
        try:
            reply = window.get_full_property(self.dpy.intern_atom(name), X.AnyPropertyType)
        except error.XError:
            return None  # the window went away
        return list(reply.value) if reply and reply.format == 32 else None

    def active(self):
        return (self.prop(self.root, "_NET_ACTIVE_WINDOW") or [0])[0]

    def popups(self):
        """The rectangles of the popups, from the top down."""
        kind = self.dpy.intern_atom("_NET_WM_WINDOW_TYPE_NOTIFICATION")
        found = []
        for i in self.prop(self.root, "_NET_CLIENT_LIST") or []:
            w = self.dpy.create_resource_object("window", i)
            if kind not in (self.prop(w, "_NET_WM_WINDOW_TYPE") or []):
                continue
            try:
                g, p = w.get_geometry(), self.root.translate_coords(w, 0, 0)
            except error.XError:
                continue
            found.append((p.y, p.x, g.width, g.height))
        assert self.program.poll() is None, f"the program ended:\n{self.output()}"
        return [(x, y, w, h) for y, x, w, h in sorted(found)]

    def settled(self, count):
        """Waits for that many popups that no longer move."""
        last = [None, 0]

        def still():
            now = self.popups()
            if now != last[0]:
                last[:] = [now, time.monotonic()]
            return len(now) == count and time.monotonic() - last[1] > 0.12
        wait_for(still, f"{count} popups at rest; now {last[0]}")
        return last[0]

    def click(self, x, y, number=1):
        xtest.fake_input(self.dpy, X.MotionNotify, x=x, y=y)
        self.dpy.sync()
        time.sleep(0.03)  # keys answer to a pointer that has been seen over them
        xtest.fake_input(self.dpy, X.ButtonPress, number)
        xtest.fake_input(self.dpy, X.ButtonRelease, number)
        self.dpy.sync()

    def move(self, x, y):
        xtest.fake_input(self.dpy, X.MotionNotify, x=x, y=y)
        self.dpy.sync()

    def press_button(self, down):
        xtest.fake_input(self.dpy, X.ButtonPress if down else X.ButtonRelease, 1)
        self.dpy.sync()

    def type_key(self, name, shift=False):
        # The sign itself has the keysym of its number, up to ÿ.
        keysym = ord(name) if len(name) == 1 else XK.string_to_keysym(name)
        code, level = next(iter(self.dpy.keysym_to_keycodes(keysym)), (0, 0))
        shift = shift or (len(name) == 1 and not name.isalpha() and level == 1)
        held = [self.dpy.keysym_to_keycode(XK.XK_Shift_L)] if shift else []
        for key in [*held, code]:
            xtest.fake_input(self.dpy, X.KeyPress, key)
        for key in [code, *held]:
            xtest.fake_input(self.dpy, X.KeyRelease, key)
        self.dpy.sync()

    def keys(self, *names):
        """All of them held at once."""
        codes = [self.dpy.keysym_to_keycode(XK.string_to_keysym(n)) for n in names]
        for code in codes:
            xtest.fake_input(self.dpy, X.KeyPress, code)
        for code in reversed(codes):
            xtest.fake_input(self.dpy, X.KeyRelease, code)
        self.dpy.sync()

    def settled_pixels(self, x, y, w, h):
        """Waits until nothing changes in this place for a moment."""
        last, since = None, time.monotonic()

        def still():
            nonlocal last, since
            now = self.root.get_image(x, y, w, h, X.ZPixmap, 0xFFFFFFFF).data
            if now != last:
                last, since = now, time.monotonic()
            return time.monotonic() - since > 0.15
        wait_for(still, "a picture at rest")
        return True

    def type(self, text):
        for ch in text:
            self.type_key(ch, shift=ch.isupper())

    def window(self, name="work", wm_class=None):
        w = self.root.create_window(0, 0, 400, 300, 0, X.CopyFromParent, background_pixel=0x336699)
        w.set_wm_name(name)
        w.set_wm_class(name, wm_class or name)
        w.map()
        wait_for(lambda: self.active() == w.id, f"{name} active")
        return w

    def pixels(self, x, y, w, h):
        data = self.root.get_image(x, y, w, h, X.ZPixmap, 0xFFFFFFFF).data
        return {data[i:i + 3][::-1].hex() for i in range(0, len(data), 4)}

    @staticmethod
    def stop(process):
        """Waits for the end; what hangs is killed, so nothing outlives a failed test."""
        try:
            return process.wait(TIMEOUT)
        except subprocess.TimeoutExpired:
            process.kill()
            return process.wait()

    def end_all(self):
        """Every process we have started, whatever went wrong before."""
        for process in reversed(self.processes):
            if process.poll() is None:
                process.terminate()
        for process in reversed(self.processes):
            try:
                process.wait(TIMEOUT)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
        shutil.rmtree(self.sockets, ignore_errors=True)

    def close(self):
        code = None
        try:
            self.bus.close()
            if self.program and self.program.poll() is None:
                self.program.send_signal(signal.SIGTERM)
                code = self.stop(self.program)
            with contextlib.suppress(error.ConnectionClosedError):  # a test may have ended the server
                self.dpy.close()
            for process in reversed(self.processes):
                if process.poll() is None:
                    process.terminate()
                    self.stop(process)
        finally:
            self.end_all()
        self.log.close()
        text = self.output()
        assert code in (0, None), f"the program ended with {code}:\n{text}"
        assert not re.search(r"runtime error|AddressSanitizer|LeakSanitizer", text), text


@pytest.fixture
def desktop(tmp_path):
    d = Desktop(tmp_path)
    d.start_notify()
    yield d
    d.close()


def png(path, rows):
    """Rows of colours like "ff0000"."""
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data)))
    raw = b"".join(b"\0" + bytes.fromhex("".join(row)) for row in rows)
    path.write_bytes(b"\x89PNG\r\n\x1a\n"
                     + chunk(b"IHDR", struct.pack(">IIBBBBB", len(rows[0]), len(rows), 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
    return str(path)


def colour_profile(name, ends):
    """An ICC profile that calibrates red, green and blue to end at these parts of the full light."""
    calibration = b"vcgt" + struct.pack(">IIHHH", 0, 0, 3, 2, 2)
    for end in ends:
        calibration += struct.pack(">HH", 0, round(end * 65535))
    text = name.encode("ascii")
    parts = {b"desc": b"desc" + struct.pack(">II", 0, len(text) + 1) + text + b"\0", b"vcgt": calibration}
    head = bytearray(128)
    head[12:20], head[36:40] = b"mntrRGB ", b"acsp"
    table, data, at = struct.pack(">I", len(parts)), b"", 132 + 12 * len(parts)
    for key, part in parts.items():
        table += key + struct.pack(">II", at + len(data), len(part))
        data += part
    return bytes(head) + table + data

# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""An X server without a screen, NexoWM on it, and a client that looks and acts."""

import os
import random
import re
import resource
import shutil
import signal
import socket
import struct
import subprocess
import sys
import time
from pathlib import Path

import pytest
from Xlib import X, XK, Xatom, Xutil, display, error
from Xlib.ext import xtest
from Xlib.protocol import display as protocol_display
from Xlib.protocol import event

sys.path.insert(0, os.environ["NDE_TESTS"])

from clean_path import hide_installed_nde  # noqa: E402

hide_installed_nde()
TIMEOUT = 5
SCREEN = (1280, 800)
SUPPRESSIONS = Path(__file__).with_name("lsan-suppressions.txt")
ROOT_COOKIE = bytes(range(16))
SANDBOX_COOKIE = bytes(range(16, 32))


def wait_for(condition, what, timeout=TIMEOUT):
    """Polls until condition() is true; its value is returned."""
    end = time.monotonic() + timeout
    while True:
        value = condition()
        if value:
            return value
        assert time.monotonic() < end, f"timed out waiting for {what}"
        time.sleep(0.01)


def write_cookie(path, cookie, number="0"):
    """An Xauthority file with one entry for this computer (FamilyLocal)."""
    def counted(data):
        return struct.pack(">H", len(data)) + data
    path.write_bytes(struct.pack(">H", 256) + counted(socket.gethostname().encode())
                     + counted(number.encode())
                     + counted(b"MIT-MAGIC-COOKIE-1") + counted(cookie))
    return str(path)


class Server:
    def __init__(self, binary, args, tmp_path):
        # A number picked by the server itself (-displayfd alone) isn't reserved:
        # two servers starting together can both take it. A given one is locked.
        # High numbers keep clear of real sessions.
        for _ in range(10):
            number = random.randrange(1000, 30000)
            if self.start(binary, args, tmp_path, number):
                return
        log = self.log_path.read_text(errors="replace")
        raise AssertionError(f"the X server did not start:\n{log}")

    def start(self, binary, args, tmp_path, number):
        read_fd, write_fd = os.pipe()
        self.log_path = tmp_path / "xserver.log"
        with open(self.log_path, "wb") as log:
            self.process = subprocess.Popen(
                [binary, f":{number}", "-displayfd", str(write_fd), "-screen", "0",
                 f"{SCREEN[0]}x{SCREEN[1]}x24", "-nolisten", "tcp", "-noreset", *args],
                pass_fds=[write_fd], stdout=log, stderr=log)
        os.close(write_fd)
        with os.fdopen(read_fd, encoding="ascii") as pipe:
            ready = pipe.readline().strip() == str(number)
        self.display = f":{number}"
        if not ready:
            self.stop()
        return ready

    def stop(self):
        self.process.terminate()
        self.process.wait(TIMEOUT)


class Session:
    """The window manager, and one connection for the test's own windows."""

    def __init__(self, server, tmp_path, config="", auth=None, language="C"):
        self.server = server
        self.log_path = tmp_path / "nexowm.log"
        self.config = tmp_path / "nexowm.conf"
        self.config.write_text(config, encoding="utf-8")
        self.env = {**os.environ, "DISPLAY": server.display, "LC_ALL": language,
                    "XDG_CONFIG_HOME": str(tmp_path), "HOME": str(tmp_path),
                    "ASAN_OPTIONS": "detect_leaks=1",
                    "LSAN_OPTIONS": f"suppressions={SUPPRESSIONS}:print_suppressions=0", "UBSAN_OPTIONS": "print_stacktrace=1"}
        for name in ("XAUTHORITY", "SESSION_MANAGER"):  # of the session in use
            self.env.pop(name, None)
        if auth:
            self.env["XAUTHORITY"] = os.environ["XAUTHORITY"] = auth
        self.log = open(self.log_path, "wb")
        self.processes = []
        self.wm = self.start_wm()
        # python-xlib keeps one table of event numbers for all connections of a
        # process, but servers with other extensions number them differently.
        protocol_display.Display.event_classes = event.event_class.copy()
        self.dpy = display.Display(server.display)
        self.dpy.set_error_handler(lambda *_: None)
        self.root = self.dpy.screen().root
        wait_for(self.check_window, "the window manager")

    def start_wm(self, *args):
        process = subprocess.Popen(
            [os.environ["NEXOWM"], "--config", str(self.config), *args], env=self.env,
            stdout=self.log, stderr=self.log,
            preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_CORE, (0, 0)))
        self.processes.append(process)
        return process

    def output(self):
        return self.log_path.read_text(encoding="utf-8", errors="replace")

    # --- looking ---------------------------------------------------------------

    def atom(self, name):
        return self.dpy.intern_atom(name)

    def prop(self, window, name):
        """A property's value as a list or bytes; None when it isn't there."""
        try:
            reply = window.get_full_property(self.atom(name), X.AnyPropertyType)
        except error.XError:
            return None
        if reply is None:
            return None
        return list(reply.value) if reply.format == 32 else bytes(reply.value)

    def check_window(self):
        return self.prop(self.root, "_NET_SUPPORTING_WM_CHECK")

    def active(self):
        return (self.prop(self.root, "_NET_ACTIVE_WINDOW") or [0])[0]

    def states(self, window):
        return {self.dpy.get_atom_name(a) for a in self.prop(window, "_NET_WM_STATE") or []}

    def stacking(self):
        return self.prop(self.root, "_NET_CLIENT_LIST_STACKING") or []

    def frame(self, window):
        """The frame's window."""
        while True:
            parent = window.query_tree().parent
            if parent == self.root:
                return window
            window = parent

    def rect(self, window):
        """The client area on the screen."""
        g = window.get_geometry()
        p = self.root.translate_coords(window, 0, 0)
        return (p.x, p.y, g.width, g.height)

    def frame_rect(self, window):
        g = self.frame(window).get_geometry()
        return (g.x, g.y, g.width, g.height)

    def visible(self, window):
        return window.get_attributes().map_state == X.IsViewable

    def eventually(self, condition, what):
        def check():
            self.dpy.sync()
            assert self.wm.poll() is None, f"nexowm ended:\n{self.output()}"
            return condition()
        return wait_for(check, what)

    # --- acting ----------------------------------------------------------------

    def window(self, title="window", size=(300, 200), at=None, setup=None, wait=True):
        w = self.root.create_window(at[0] if at else 0, at[1] if at else 0, *size, 0,
                                    X.CopyFromParent, background_pixel=0x336699,
                                    event_mask=X.StructureNotifyMask)
        w.set_wm_name(title)
        w.set_wm_protocols([self.atom("WM_DELETE_WINDOW")])
        if at:
            w.set_wm_normal_hints(flags=Xutil.USPosition)
        if setup:
            setup(w)
        w.map()
        if wait:
            self.eventually(lambda: self.visible(w), f"{title} to appear")
        return w

    def message(self, window, kind, *data):
        values = (list(data) + [0] * 5)[:5]
        self.root.send_event(
            event.ClientMessage(window=window, client_type=self.atom(kind), data=(32, values)),
            event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
        self.dpy.sync()

    def move_pointer(self, x, y):
        xtest.fake_input(self.dpy, X.MotionNotify, x=x, y=y)
        self.dpy.sync()

    def button(self, press, number=1):
        xtest.fake_input(self.dpy, X.ButtonPress if press else X.ButtonRelease, number)
        self.dpy.sync()

    def click(self, x, y, number=1):
        self.move_pointer(x, y)
        self.button(True, number)
        self.button(False, number)

    def key(self, name, press):
        code = self.dpy.keysym_to_keycode(XK.string_to_keysym(name))
        xtest.fake_input(self.dpy, X.KeyPress if press else X.KeyRelease, code)
        self.dpy.sync()

    def keys(self, combo):
        names = combo.split("+")
        for name in names:
            self.key(name, True)
        for name in reversed(names):
            self.key(name, False)

    def drag(self, start, *points, release=True):
        self.move_pointer(*start)
        self.button(True)
        for p in points:
            self.move_pointer(*p)
        if release:
            self.button(False)

    def settled(self):
        """Waits until the manager has handled everything sent so far."""
        probe = self.root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
        self.message(probe, "_NET_REQUEST_FRAME_EXTENTS")
        self.eventually(lambda: self.prop(probe, "_NET_FRAME_EXTENTS"), "an answer")
        probe.destroy()

    def close(self):
        """Ends everything; a crash or a sanitizer report fails the test."""
        self.dpy.close()
        if self.wm.poll() is None:
            self.wm.send_signal(signal.SIGTERM)
        code = self.wm.wait(TIMEOUT)
        for process in self.processes:
            if process.poll() is None:
                process.kill()
                process.wait(TIMEOUT)
        self.log.close()
        text = self.output()
        assert code == 0, f"nexowm ended with {code}:\n{text}"
        assert not re.search(r"runtime error|AddressSanitizer|LeakSanitizer", text), text


@pytest.fixture
def xserver(tmp_path, request):
    binary = os.environ.get("NEXOWM_TEST_XSERVER") or shutil.which("Xvfb")
    assert binary, "Xvfb is needed for these tests"
    marker = request.node.get_closest_marker("server_args")
    server = Server(binary, marker.args[0](tmp_path) if marker else [], tmp_path)
    yield server
    server.stop()


@pytest.fixture
def wm(xserver, tmp_path, request):
    marker = request.node.get_closest_marker("config")
    session = Session(xserver, tmp_path, marker.args[0] if marker else "")
    yield session
    session.close()


def pytest_configure(config):
    config.addinivalue_line("markers", "config(text): the settings file")
    config.addinivalue_line("markers", "server_args(function): more arguments for the X server")

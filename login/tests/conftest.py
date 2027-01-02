# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""A computer with its own users and passwords (see run-isolated.sh) that starts nexo-login."""

import contextlib
import importlib.util
import os
import pwd
import resource
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path

import pytest
from Xlib import XK, X, display
from Xlib.ext import xtest

if os.environ.get("NEXO_ISOLATED") != "yes":
    raise pytest.UsageError("these tests need tests/run-isolated.sh, never your own system")

sys.path.insert(0, os.environ["NDE_TESTS"])
_spec = importlib.util.spec_from_file_location("nde_conftest",
                                               Path(os.environ["NDE_TESTS"]) / "conftest.py")
nde = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(nde)

PROGRAMS = Path("/run/programs")
# The installed NDE has just been hidden, and these with it: they are the ones to test.
os.environ["PATH"] = os.pathsep.join((str(PROGRAMS), os.environ["PATH"]))
PASSWORD = "right one"
SCREEN = (1280, 800)
TIMEOUT = 20
SERVER = os.environ.get("NDE_TEST_XSERVER") or shutil.which("Xvfb")


def wait_for(condition, what, timeout=TIMEOUT):
    return nde.wait_for(condition, what, timeout)


def no_cores():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))


LEFT, RIGHT = (200, 40, 40), (40, 200, 40)


def write_picture(file):
    """Two halves, with a sharp edge in the middle."""
    row = b"\0" + bytes(LEFT) * (SCREEN[0] // 2) + bytes(RIGHT) * (SCREEN[0] // 2)

    def part(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    file.write_bytes(b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", *SCREEN, 8, 2, 0, 0, 0))
                     + part(b"IDAT", zlib.compress(row * SCREEN[1])) + part(b"IEND", b""))
    file.chmod(0o644)


def write_settings(**settings):
    folder = Path(pwd.getpwnam("anna").pw_dir) / ".config/nexo"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "settings.conf").write_text(
        "".join(f"{k.replace('_', '-')}={v}\n" for k, v in settings.items()), encoding="utf-8")
    for path in (folder.parent, folder, folder / "settings.conf"):
        os.chown(path, 1000, 1000)


class Screen:
    """What somebody in front of an X server sees and does."""

    def __init__(self, name, cookie_file=None):
        self.name = name
        if cookie_file:
            # python-xlib doesn't know entries for every host, so it gets its own.
            cookie = cookie_file.read_bytes()[-16:]
            own = cookie_file.parent / f"test-{name[1:]}"
            parts = [socket.gethostname().encode(), name[1:].encode(), b"MIT-MAGIC-COOKIE-1", cookie]
            own.write_bytes(struct.pack(">H", 256) + b"".join(struct.pack(">H", len(p)) + p for p in parts))
            os.environ["XAUTHORITY"] = str(own)
        self.dpy = display.Display(name)
        self.root = self.dpy.screen().root

    def pixels(self, x, y, w, h):
        return nde.Desktop.pixels(self, x, y, w, h)

    def colours(self):
        """How much of each colour is on the screen."""
        data = self.root.get_image(0, 0, *SCREEN, X.ZPixmap, 0xFFFFFFFF).data
        out = {}
        for i in range(0, len(data), 4 * 7):
            colour = data[i:i + 3]
            out[colour] = out.get(colour, 0) + 1
        return out

    def ground(self):
        colours = self.colours()
        return max(colours, key=colours.get)[::-1].hex()

    def settled(self):
        """The picture, when it has stopped changing."""
        last = [None, 0]

        def still():
            now = self.root.get_image(0, 0, *SCREEN, X.ZPixmap, 0xFFFFFFFF).data
            last[1] = last[1] + 1 if now == last[0] else 0
            last[0] = now
            time.sleep(0.05)
            return last[1] >= 4

        wait_for(still, "a still picture")
        return last[0]

    def save(self, path):
        data = self.root.get_image(0, 0, *SCREEN, X.ZPixmap, 0xFFFFFFFF).data
        rgb = bytearray(len(data) // 4 * 3)
        rgb[0::3], rgb[1::3], rgb[2::3] = data[2::4], data[1::4], data[0::4]
        Path(path).write_bytes(b"P6 %d %d 255\n" % SCREEN + rgb)

    def key(self, name, *held):
        codes = [self.dpy.keysym_to_keycode(XK.string_to_keysym(k)) for k in (*held, name)]
        for code in codes:
            xtest.fake_input(self.dpy, X.KeyPress, code)
        for code in reversed(codes):
            xtest.fake_input(self.dpy, X.KeyRelease, code)
        self.dpy.sync()

    def type(self, text):
        for letter in text:
            self.key({" ": "space"}.get(letter, letter))

    def move(self, x, y):
        xtest.fake_input(self.dpy, X.MotionNotify, x=x, y=y)
        self.dpy.sync()

    def click(self, x, y):
        self.move(x, y)
        xtest.fake_input(self.dpy, X.ButtonPress, 1)
        xtest.fake_input(self.dpy, X.ButtonRelease, 1)
        self.dpy.sync()

    def windows(self, wm_class):
        out = []
        for child in self.root.query_tree().children:
            for window in (child, *child.query_tree().children):
                name = window.get_wm_class()
                if name and wm_class in name and window.get_attributes().map_state == X.IsViewable:
                    out.append(window)
        return out

    def close(self):
        self.dpy.close()


class Computer:
    def __init__(self, folder):
        self.folder = folder
        folder.chmod(0o755)
        self.run = Path("/run/nexo-login")  # where locked screens look for it
        self.sessions = folder / "xsessions"
        self.sessions.mkdir()
        self.log = folder / "log"
        self.process = None
        self.settings = {}
        self.add_session("test", "Test", f"echo $$ > $HOME/pid; id > $HOME/id; env > $HOME/env; "
                                         f"ls -l /proc/self/fd > $HOME/fds; exec sleep 1000")

    def add_session(self, name, shown, script):
        program = self.folder / f"session-{name}"
        program.write_text(f"#!{shutil.which('bash')}\n{script}\n", encoding="utf-8")
        program.chmod(0o755)
        (self.sessions / f"{name}.desktop").write_text(
            f"[Desktop Entry]\nType=XSession\nName={shown}\nExec={program} \"two words\"\n"
            "DesktopNames=NDE;Test;\n", encoding="utf-8")

    def start(self, **settings):
        self.settings = {
            "Server": SERVER, "ServerArguments": f"-screen 0 {SCREEN[0]}x{SCREEN[1]}x24 -nolisten tcp",
            "Terminal": 0, "Greeter": PROGRAMS / "nexo-greeter", "GreeterUser": "greeter",
            "SessionWrapper": PROGRAMS / "nexo-login-session", "SessionFolders": self.sessions,
            "HiddenUsers": "hidden,old", "Path": os.environ["PATH"], "RunFolder": self.run,
            "StateFolder": self.folder / "state", **settings}
        config = self.folder / "login.conf"
        config.write_text("".join(f"{k}={v}\n" for k, v in self.settings.items()), encoding="utf-8")
        env = {**os.environ, "NEXO_LOGIN_DATA_DIR": str(PROGRAMS), "LC_ALL": "C.UTF-8",
               "ASAN_OPTIONS": "detect_leaks=0", "SECRET_OF_ROOT": "x"}
        with open(self.log, "ab") as log:
            self.process = subprocess.Popen([PROGRAMS / "nexo-login", "--config", config], env=env,
                                            stdout=log, stderr=log, preexec_fn=no_cores)
        return self

    def output(self):
        return self.log.read_text(encoding="utf-8", errors="replace")

    def servers(self):
        """The cookie files of root for the servers that run now, with their process."""
        out = {}
        for proc in Path("/proc").glob("[0-9]*/cmdline"):
            try:
                words = proc.read_bytes().split(b"\0")
            except OSError:
                continue
            if b"-displayfd" in words and b"-auth" in words:
                auth = Path(os.fsdecode(words[words.index(b"-auth") + 1]))
                if auth.exists():
                    out[auth] = int(proc.parent.name)
        return out

    def server(self):
        """The display and the cookie file of root for the newest server."""
        for auth, pid in sorted(self.servers().items(), key=lambda one: -one[1]):
            # One that has picked its number itself has no lock file, but a socket.
            sockets = sorted(Path("/tmp/.X11-unix").glob("X*"), key=lambda s: s.stat().st_mtime_ns)
            if sockets:
                self.server_pid = pid
                return ":" + sockets[-1].name[1:], auth
        return None

    def greeters(self):
        """How many login screens there are, without those that have ended and nobody waits for."""
        count = 0
        for stat in Path("/proc").glob("[0-9]*/stat"):
            with contextlib.suppress(OSError):
                count += "(nexo-greeter)" in (text := stat.read_text()) and text.rpartition(")")[2].split()[0] != "Z"
        return count

    def screen(self, opened=True):
        """The login screen, when it is there, with everybody on it unless it still has the time."""
        why = []

        def there():
            assert self.process.poll() is None, self.output()
            found = self.server()
            if not found:
                return None
            try:
                screen = Screen(*found)
            except Exception as problem:  # noqa: BLE001 - gone again, or not ready yet
                why[:] = [repr(problem)]
                return None
            if screen.windows("nexo-greeter") and screen.ground() != "000000":
                return screen
            screen.close()
            return None

        try:
            screen = wait_for(there, "the login screen")
        except AssertionError as problem:
            raise AssertionError(f"{problem} {why} {self.output()}") from None
        screen.settled()
        if opened:
            screen.key("space")  # away with the time
            time.sleep(0.1)
            screen.settled()
        return screen

    def session(self, user, name="pid"):
        file = Path(pwd.getpwnam(user).pw_dir) / name
        try:
            return wait_for(lambda: file.exists() and file.read_text(encoding="utf-8"), "the session")
        except AssertionError as problem:
            log = file.parent / ".local/state/nexo/session.log"
            told = log.read_text(encoding="utf-8") if log.exists() else "no log of a session"
            raise AssertionError(f"{problem}; {told}; {self.output()}") from None

    def stop(self):
        if self.process and self.process.poll() is None:
            self.process.terminate()
            self.process.wait(TIMEOUT)


def alive(pid):
    try:
        return "\nState:\tZ" not in Path(f"/proc/{int(pid)}/status").read_text()
    except OSError:
        return False


@pytest.fixture
def computer():
    for home in Path("/run/home").iterdir():
        for name in ("pid", "id", "env", "fds", ".face"):
            (home / name).unlink(missing_ok=True)
        shutil.rmtree(home / ".config", ignore_errors=True)
    os.environ.pop("XAUTHORITY", None)
    # Not tmp_path, which other users can't get into.
    folder = Path(tempfile.mkdtemp(prefix="computer-", dir="/run"))
    out = Computer(folder)
    yield out
    out.stop()
    text = out.output() if out.log.exists() else ""
    assert "Sanitizer" not in text and "runtime error" not in text, text

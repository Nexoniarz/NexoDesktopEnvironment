# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The locked screen: nothing gets past it but the user's password."""

import contextlib
import os
import pwd
import signal
import subprocess
import time
from pathlib import Path

import pytest
from conftest import (LEFT, PASSWORD, PROGRAMS, RIGHT, SCREEN, SERVER, TIMEOUT, Screen, alive, no_cores, wait_for,
                      write_picture, write_settings)
from jeepney import DBusAddress, HeaderFields, MessageType, new_error, new_method_return, new_signal
from jeepney.io.blocking import open_dbus_connection
from Xlib import X

RED = 0xFF0000


class Place:
    """An X server where anna works, with a window that writes down what is typed."""

    def __init__(self, folder):
        self.folder = folder
        self.log = open(folder / "log", "wb")
        self.children = []
        read_fd, write_fd = os.pipe()
        self.server = subprocess.Popen(
            [SERVER, "-displayfd", str(write_fd), "-screen", "0", f"{SCREEN[0]}x{SCREEN[1]}x24",
             "-nolisten", "tcp", "-ac"], pass_fds=[write_fd], stdout=self.log, stderr=self.log)
        os.close(write_fd)
        with os.fdopen(read_fd, encoding="ascii") as pipe:
            self.display = ":" + pipe.readline().strip()
        self.screen = Screen(self.display)
        self.window = self.make_window(RED)
        self.window.set_input_focus(X.RevertToParent, X.CurrentTime)
        self.screen.dpy.sync()
        self.typed()

    def make_window(self, colour, override=True):
        root = self.screen.root
        window = root.create_window(0, 0, *SCREEN, 0, X.CopyFromParent, background_pixel=colour,
                                    override_redirect=override,
                                    event_mask=X.KeyPressMask | X.ButtonPressMask)
        window.map()
        self.screen.dpy.sync()
        return window

    def typed(self):
        """How many keys and buttons have reached the program."""
        self.screen.dpy.sync()
        return sum(self.screen.dpy.next_event().type in (X.KeyPress, X.ButtonPress)
                   for _ in range(self.screen.dpy.pending_events()))

    def start(self, program, *args, env=None, pass_fds=()):
        anna = pwd.getpwnam("anna")
        process = subprocess.Popen(
            [PROGRAMS / program, *args], stdout=self.log, stderr=self.log, pass_fds=pass_fds,
            preexec_fn=no_cores, user=anna.pw_uid, group=anna.pw_gid, extra_groups=[], cwd="/",
            env={"PATH": os.environ["PATH"], "HOME": anna.pw_dir, "DISPLAY": self.display, "USER": "anna",
                 "LC_ALL": "C.UTF-8", "ASAN_OPTIONS": "detect_leaks=0", **(env or {})})
        self.children.append(process)
        return process

    def lock(self):
        read_fd, write_fd = os.pipe()
        process = self.start("nexo-lock", "--ready-fd", str(write_fd), pass_fds=[write_fd])
        os.close(write_fd)
        with os.fdopen(read_fd, "rb") as pipe:
            assert pipe.read(1) == b"1", self.output()
        self.screen.settled()
        return process

    def shows(self, colour):
        name = colour.to_bytes(3, "little")
        return any(k == name and n > 100 for k, n in self.screen.colours().items())

    def unlock(self, password=PASSWORD):
        self.screen.key("space")  # away with the curtain
        time.sleep(0.3)
        self.screen.settled()
        self.screen.type(password)
        self.screen.key("Return")

    def output(self):
        return (self.folder / "log").read_text(encoding="utf-8", errors="replace")

    def lock_windows(self):
        """The processes of nexo-lock, without the first one."""
        out = []
        for stat in Path("/proc").glob("[0-9]*/stat"):
            try:
                name, rest = stat.read_text().rsplit(")", 1)
            except OSError:
                continue
            if name.endswith("(nexo-lock") and int(rest.split()[1]) in [c.pid for c in self.children]:
                out.append(int(stat.parent.name))
        return sorted(out)

    def close(self):
        self.screen.close()
        for child in self.children:
            child.kill()
            child.wait(10)
        self.server.terminate()
        self.server.wait(10)
        self.log.close()
        text = self.output()
        assert "Sanitizer" not in text and "runtime error" not in text, text


@pytest.fixture
def place(computer):
    out = Place(computer.folder)
    yield out
    out.close()


def test_the_password_opens_it(place):
    assert place.shows(RED)
    lock = place.lock()
    assert not place.shows(RED), "nothing of the desktop can be seen"
    place.unlock()
    assert lock.wait(10) == 0, place.output()
    assert place.shows(RED)
    assert place.typed() == 0, "the password has reached a program"


@pytest.mark.parametrize("own", [True, False], ids=["own", "of-the-desktop"])
@pytest.mark.parametrize("blur", ["yes", "no"])
def test_the_picture_behind_it(place, own, blur):
    """Sharp behind the time, and darker behind the password; blurred if that is wanted."""
    picture = place.folder / "picture"
    write_picture(picture)
    if own:
        write_settings(lock_background="picture", lock_picture=picture, wallpaper="/none", lock_blur=blur)
    else:
        write_settings(wallpaper=picture, lock_picture="/none", lock_blur=blur)
    lock = place.lock()
    line = (SCREEN[0] // 2 - 60, 20, 120, 1)
    left, right = (bytes(c).hex() for c in (LEFT, RIGHT))
    assert place.screen.pixels(*line) == {left, right}, "as it is"
    place.screen.key("space")
    time.sleep(0.5)
    place.screen.settled()
    behind = place.screen.pixels(*line)
    assert left not in behind and right not in behind, "darker"
    assert len(behind) > 10 if blur == "yes" else len(behind) == 2, behind
    place.screen.type(PASSWORD)
    place.screen.key("Return")
    assert lock.wait(TIMEOUT) == 0


@pytest.mark.parametrize("password", ["wrong", "", "x" * 600])
def test_a_wrong_password_does_not(place, password):
    lock = place.lock()
    place.unlock(password)
    time.sleep(1)
    place.screen.settled()
    assert lock.poll() is None and not place.shows(RED)
    for _ in range(600):
        place.screen.key("BackSpace")
    place.screen.type(PASSWORD)
    place.screen.key("Return")
    assert lock.wait(10) == 0, place.output()


def test_a_crash_does_not_open_it(place):
    lock = place.lock()
    for _ in range(3):
        before = place.lock_windows()
        assert len(before) == 2, "the window, and who checks the password"
        for pid in before:
            with contextlib.suppress(ProcessLookupError):  # one may have ended the other
                os.kill(pid, signal.SIGKILL)
            assert not place.shows(RED)
        place.screen.type("abc")
        wait_for(lambda: len(place.lock_windows()) == 2 and not set(place.lock_windows()) & set(before),
                 "a new window")
        assert not place.shows(RED)
    place.screen.settled()
    assert lock.poll() is None
    assert place.typed() == 0, "nothing is typed into programs meanwhile"
    time.sleep(0.5)
    place.screen.key("Escape")
    place.screen.key("Escape")
    place.screen.settled()
    place.unlock()
    assert lock.wait(10) == 0, place.output()


def test_signals_do_not_open_it(place):
    lock = place.lock()
    for number in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
        for pid in (lock.pid, *place.lock_windows()):
            os.kill(pid, number)
    time.sleep(1)
    assert lock.poll() is None and not place.shows(RED)


def test_new_windows_stay_below(place):
    place.lock()
    for _ in range(5):
        place.make_window(RED)
    place.window.configure(stack_mode=X.Above)
    wait_for(lambda: not place.shows(RED), "the locked screen on top again")
    time.sleep(0.3)
    assert not place.shows(RED)
    place.screen.click(400, 300)
    place.screen.type("abc")
    assert place.typed() == 0


def test_waits_for_an_open_menu(place):
    """A menu has the keyboard and the mouse; it isn't locked before they are free."""
    dpy = place.screen.dpy
    assert place.window.grab_keyboard(True, X.GrabModeAsync, X.GrabModeAsync, X.CurrentTime) == 0
    read_fd, write_fd = os.pipe()
    os.set_blocking(read_fd, False)
    place.start("nexo-lock", "--ready-fd", str(write_fd), pass_fds=[write_fd])
    os.close(write_fd)
    wait_for(lambda: not place.shows(RED), "the cover")
    time.sleep(0.5)
    with pytest.raises(BlockingIOError):
        os.read(read_fd, 1)
    dpy.ungrab_keyboard(X.CurrentTime)
    dpy.sync()
    os.set_blocking(read_fd, True)
    assert os.read(read_fd, 1) == b"1"
    os.close(read_fd)


def test_only_once(place):
    lock = place.lock()
    assert place.start("nexo-lock").wait(10) == 0
    assert lock.poll() is None and not place.shows(RED)


def test_not_without_a_way_back(place):
    """Without rules in PAM nobody could get in again, so it isn't locked at all."""
    rules = Path("/etc/pam.d/nexo-lock")
    away = rules.with_name("away")
    rules.rename(away)
    try:
        assert place.start("nexo-lock").wait(10) == 1
    finally:
        away.rename(rules)
    assert "PAM" in place.output() and place.shows(RED)


# --- when it is locked ---------------------------------------------------------

class System:
    """The parts of logind and of the desktop's settings that nexo-lock-watch asks."""

    def __init__(self, folder, settings):
        self.settings = settings
        address = f"unix:path={folder}/bus"
        config = folder / "bus.conf"
        config.write_text(f"""<busconfig><type>session</type><listen>{address}</listen>
            <auth>EXTERNAL</auth><auth>ANONYMOUS</auth><allow_anonymous/>
            <policy context="default"><allow user="*"/><allow send_destination="*" eavesdrop="true"/>
            <allow eavesdrop="true"/><allow own="*"/></policy></busconfig>""", encoding="utf-8")
        self.daemon = subprocess.Popen(["dbus-daemon", f"--config-file={config}", "--nofork"])
        wait_for((folder / "bus").exists, "the bus")
        self.address = address
        self.bus = open_dbus_connection(address, enable_fds=True)
        from jeepney import message_bus
        for name in ("org.freedesktop.login1", "org.nexodesktop.Settings"):
            self.bus.send_and_get_reply(message_bus.RequestName(name))
        self.held = None
        self.slept = 0  # how often it was asked to

    def serve(self, until, what, timeout=20):
        end = time.monotonic() + timeout
        while not until():
            assert time.monotonic() < end, f"timed out waiting for {what}"
            try:
                message = self.bus.receive(timeout=0.1)
            except TimeoutError:
                continue
            if message.header.message_type != MessageType.method_call:
                continue
            member = message.header.fields[HeaderFields.member]
            if member == "Inhibit":
                self.held, theirs = os.pipe()
                os.set_blocking(self.held, False)
                self.bus.send(new_method_return(message, "h", (theirs,)))
                os.close(theirs)
            elif member == "GetSession":
                self.bus.send(new_method_return(message, "o", ("/org/freedesktop/login1/session/_1",)))
            elif member == "Suspend":
                self.slept += 1
                self.bus.send(new_method_return(message))
            elif member == "GetAll":
                self.bus.send(new_method_return(message, "a{sv}", (self.settings,)))
            else:
                self.bus.send(new_error(message, "org.freedesktop.DBus.Error.UnknownMethod"))

    def signal(self, path, interface, member, signature=None, body=()):
        self.bus.send(new_signal(DBusAddress(path, interface=interface), member, signature, body))

    def sleep_is_free(self):
        try:
            return os.read(self.held, 1) == b""
        except BlockingIOError:
            return False

    def close(self):
        self.bus.close()
        self.daemon.terminate()
        self.daemon.wait(10)


@pytest.fixture
def watch(place):
    systems = []

    def start(**settings):
        system = System(place.folder, settings)
        systems.append(system)
        system.process = place.start("nexo-lock-watch", env={
            "XDG_SESSION_ID": "1", "DBUS_SYSTEM_BUS_ADDRESS": system.address,
            "DBUS_SESSION_BUS_ADDRESS": system.address})
        system.serve(lambda: system.held is not None, "the hold on sleeping")
        end = time.monotonic() + 0.5
        system.serve(lambda: time.monotonic() > end, "the rest of the questions")
        return system

    yield start
    for system in systems:
        system.close()
    subprocess.run(["pkill", "-KILL", "-x", "nexo-lock"], check=False)  # in our own namespace


MANAGER = ("/org/freedesktop/login1", "org.freedesktop.login1.Manager", "PrepareForSleep", "b")


def test_locked_before_sleeping(place, watch):
    system = watch(LockAfter=("u", 0), LockOnSleep=("b", True))
    first = system.held
    system.signal(*MANAGER, (True,))
    system.serve(system.sleep_is_free, "the system to be let go")
    assert not place.shows(RED), "it is locked when the computer may sleep"
    system.signal(*MANAGER, (False,))
    system.serve(lambda: system.held != first, "a new hold for the next time")


def test_sleeping_without_a_lock(place, watch):
    system = watch(LockAfter=("u", 0), LockOnSleep=("b", False))
    system.signal(*MANAGER, (True,))
    system.serve(system.sleep_is_free, "the system to be let go")
    assert place.shows(RED)


def test_locked_by_the_system(place, watch):
    system = watch(LockAfter=("u", 0), LockOnSleep=("b", False))
    session = "org.freedesktop.login1.Session"
    system.signal("/org/freedesktop/login1/session/_2", session, "Lock")
    time.sleep(1)
    assert place.shows(RED), "that was another session"
    system.signal("/org/freedesktop/login1/session/_1", session, "Lock")
    wait_for(lambda: not place.shows(RED), "the locked screen")


def test_locked_when_nobody_is_there(place, watch):
    """The shortest time that can be set is a minute."""
    place.screen.key("a")
    start = time.monotonic()
    watch(LockAfter=("u", 1), LockOnSleep=("b", False))
    time.sleep(45)
    assert place.shows(RED)
    wait_for(lambda: not place.shows(RED), "the locked screen", 30)
    assert time.monotonic() - start > 58


def test_a_screensaver_over_the_locked_screen(place):
    """It hides the question, and what wakes it is no part of the password."""
    anna = Path(pwd.getpwnam("anna").pw_dir) / ".config/nexo"
    anna.mkdir(parents=True, exist_ok=True)
    for folder in (anna.parent, anna):
        folder.chmod(0o755)
    settings = anna / "settings.conf"
    settings.write_text("screensaver=black\nscreensaver-after=1\n", encoding="utf-8")
    place.screen.key("a")
    place.start("nexo-lock")
    wait_for(lambda: len(place.screen.colours()) > 3, "the locked screen")
    wait_for(lambda: set(place.screen.colours()) == {bytes(3)}, "the screensaver", 75)
    place.screen.key("x")
    wait_for(lambda: len(place.screen.colours()) > 3, "the locked screen again")
    place.unlock()
    wait_for(lambda: place.shows(RED), "the password is right without that key")
    settings.unlink()


def test_a_screensaver_when_nobody_is_there(place, watch):
    place.screen.key("a")
    watch(LockAfter=("u", 0), LockOnSleep=("b", False), Screensaver=("s", "black"), ScreensaverAfter=("u", 1))
    time.sleep(40)
    assert place.shows(RED)
    wait_for(lambda: not place.shows(RED), "the screensaver", 30)
    place.screen.key("a")
    wait_for(lambda: place.shows(RED), "the screen at once, without a password")


def test_sleeps_when_nobody_is_there(place, watch):
    place.screen.key("a")
    system = watch(LockAfter=("u", 0), LockOnSleep=("b", False), SleepAfter=("u", 1))
    end = time.monotonic() + 45
    system.serve(lambda: time.monotonic() > end, "most of the minute", 50)
    assert system.slept == 0
    system.serve(lambda: system.slept == 1, "sleep", 30)


def test_the_watch_ends_with_the_server(place, watch):
    system = watch(LockAfter=("u", 1), LockOnSleep=("b", False))
    system.process.terminate()
    assert system.process.wait(10) == 0
    assert not alive(system.process.pid)

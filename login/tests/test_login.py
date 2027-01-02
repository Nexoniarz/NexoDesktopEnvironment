# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""People come in with their password, as themselves, and nobody else does."""

import os
import pwd
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

import pytest
from conftest import (LEFT, PASSWORD, PROGRAMS, SCREEN, SERVER, alive, no_cores, wait_for, write_picture,
                      write_settings)

HOME = Path("/run/home")
FIRST = (SCREEN[0] // 2 - 130, SCREEN[1] // 2)  # Anna, left of jan
SECOND = (SCREEN[0] // 2 + 130, SCREEN[1] // 2)

OPTIONS = (SCREEN[0] // 2 - 54, SCREEN[1] // 2 + 92, 100, 22)  # the words "Sign-in options"


def log_in(screen, person=FIRST, password=PASSWORD):
    screen.click(*person)
    time.sleep(0.3)  # until PAM has asked
    screen.settled()
    screen.type(password)
    screen.key("Return")


def test_comes_in_as_the_user(computer):
    log_in(computer.start().screen())
    pid = computer.session("anna")
    words = computer.session("anna", "id")
    assert "uid=1000(anna) gid=1000(anna)" in words and "991(sound)" in words, words
    assert "992(frompam)" in words, "what PAM adds is kept"
    assert "0(root)" not in words, words
    env = dict(line.split("=", 1) for line in computer.session("anna", "env").splitlines() if "=" in line)
    assert env["HOME"] == "/run/home/anna" and env["USER"] == env["LOGNAME"] == "anna"
    assert env["XDG_CURRENT_DESKTOP"] == "NDE:Test" and env["XDG_SESSION_TYPE"] == "x11"
    assert env["FROM_PROFILE"] == "yes", "the wrapper reads the profile"
    assert "SECRET_OF_ROOT" not in env and "NEXO_LOGIN_CHANNEL" not in env, env
    cookie = Path(env["XAUTHORITY"]).stat()
    assert (cookie.st_uid, cookie.st_mode & 0o777) == (1000, 0o600)
    fds = computer.session("anna", "fds")
    assert "socket:" not in fds, f"nothing of ours is open in the session: {fds}"
    assert alive(pid)


def test_the_login_screen_comes_back(computer):
    log_in(computer.start().screen())
    pid = int(computer.session("anna"))
    first = computer.server()
    os.kill(pid, signal.SIGTERM)
    screen = computer.screen()
    assert computer.server() != first, "a new server for the next one"
    assert not alive(pid)
    # The one of the last time has the keyboard.
    (HOME / "anna" / "pid").unlink()
    screen.key("Return")
    time.sleep(0.3)
    screen.settled()
    screen.type(PASSWORD)
    screen.key("Return")
    computer.session("anna")


def test_the_server_stays_for_the_whole_session(computer):
    """NixOS says -terminate: the first program that ends would take the server with it."""
    computer.add_session("test", "Test", "xdpyinfo > /dev/null; sleep 0.5; xdpyinfo > /dev/null && echo $$ > $HOME/pid; "
                                         "exec sleep 1000")
    arguments = f"-screen 0 {SCREEN[0]}x{SCREEN[1]}x24 -nolisten tcp -terminate -noreset"
    log_in(computer.start(ServerArguments=arguments).screen())
    assert alive(computer.session("anna"))


def test_a_wrong_password(computer):
    screen = computer.start().screen()
    log_in(screen, password="wrong")
    time.sleep(0.5)
    screen.settled()
    assert not (HOME / "anna" / "pid").exists()
    screen.type(PASSWORD)  # it asks again
    screen.key("Return")
    computer.session("anna")


def test_the_other_one(computer):
    screen = computer.start().screen()
    log_in(screen, FIRST, "")
    screen.key("Escape")
    screen.settled()
    log_in(screen, SECOND)
    assert "uid=1001(jan)" in computer.session("jan", "id")
    assert not (HOME / "anna" / "pid").exists()


def test_changing_ones_mind_quickly(computer):
    """A process that asks for a password may be ended before it has really begun."""
    screen = computer.start().screen()
    for _ in range(15):
        screen.key("Return")
        screen.key("Escape")
    screen.settled()
    assert computer.process.poll() is None, computer.output()
    log_in(screen, SECOND)
    computer.session("jan")


def test_an_expired_password(computer):
    shadow = Path("/etc/shadow")
    before = shadow.read_text(encoding="utf-8")
    try:
        screen = computer.start(HiddenUsers="hidden,anna,jan").screen()
        screen.settled()  # the only one is chosen already
        for answer in (PASSWORD, PASSWORD, "quite new here", "quite new here"):
            time.sleep(0.5)
            screen.settled()
            screen.type(answer)
            screen.key("Return")
        computer.session("old")
        assert shadow.read_text(encoding="utf-8") != before
    finally:
        shadow.write_text(before, encoding="utf-8")


def test_ends_in_order(computer):
    log_in(computer.start().screen())
    pid = computer.session("anna")
    display = computer.server()[0]
    computer.process.terminate()
    assert computer.process.wait(20) == 0, computer.output()
    assert not alive(pid)
    assert not Path(f"/tmp/.X11-unix/X{display[1:]}").exists()
    assert not list(computer.run.glob("auth-*")), "the cookies are gone"


def test_the_server_dies(computer):
    log_in(computer.start().screen())
    pid = computer.session("anna")
    computer.server()
    os.kill(computer.server_pid, signal.SIGKILL)
    computer.screen()
    assert not alive(pid), "the session doesn't go on without a screen"


def test_without_a_password_once(computer):
    computer.start(AutoLogin="jan")
    pid = int(computer.session("jan"))
    assert "uid=1001(jan)" in computer.session("jan", "id")
    os.kill(pid, signal.SIGTERM)
    computer.screen()


def test_waits_for_the_graphics_card(computer):
    """The X server can't start until its driver is there; that is no reason to ask for a password."""
    tries = computer.folder / "tries"
    late = computer.folder / "late-server"
    late.write_text(f"#!{shutil.which('bash')}\necho x >> {tries}\n[ $(wc -l < {tries}) -gt 3 ] || exit 1\n"
                    f"exec {SERVER} \"$@\"\n", encoding="utf-8")
    late.chmod(0o755)
    since = time.monotonic()
    computer.start(Server=late, AutoLogin="jan")
    computer.session("jan")
    assert time.monotonic() - since > 0.5 + 1 + 1.5, "it waits longer each time"


def test_root_never_comes_in_without_one(computer):
    computer.start(AutoLogin="root")
    computer.screen()
    assert "without a password" in computer.output()


def test_a_login_screen_that_crashes(computer):
    computer.start(Greeter=shutil.which("false"))
    assert computer.process.wait(30) == 1
    assert "doesn't stay up" in computer.output()


def test_the_look_and_picture_of_a_user(computer):
    config = HOME / "anna" / ".config" / "nexo"
    config.mkdir(parents=True)
    (config / "settings.conf").write_text("theme=dark\nwallpaper-colour=violet\n", encoding="utf-8")
    os.system("chown -R anna /run/home/anna/.config")
    # A pipe would keep us waiting, and a link would show what is not theirs.
    os.mkfifo(HOME / "anna" / ".face")
    os.chown(HOME / "anna" / ".face", 1000, 1000)
    (HOME / "jan" / ".face").symlink_to("/etc/shadow")
    plain = computer.start().screen()
    assert not list((computer.run / "faces").iterdir())
    before = plain.ground()
    log_in(plain, SECOND, "")
    plain.settled()
    assert plain.ground() != before, "each one has their own colour"


@pytest.mark.parametrize("shown", ["yes", "no"])
def test_the_wallpaper_of_a_user(computer, shown):
    """Behind the time, unless its owner doesn't want everybody to see it."""
    # Only its owner can read it: what the login screen gets is a copy.
    picture = HOME / "anna" / "wall.png"
    write_picture(picture)
    picture.chmod(0o600)
    os.chown(picture, 1000, 1000)
    write_settings(wallpaper=picture, lock_at_login=shown)
    screen = computer.start().screen(opened=False)
    assert (computer.run / "faces" / "1000-wallpaper").exists() == (shown == "yes")
    there = screen.pixels(20, 20, 1, 1) == {bytes(LEFT).hex()}
    assert there == (shown == "yes")
    screen.key("space")
    time.sleep(0.5)
    screen.settled()
    log_in(screen)
    computer.session("anna")


# --- a login screen that somebody has taken over -----------------------------

BAD_GREETER = """#!{python}
import os, socket, sys, time
s = socket.socket(fileno=int(os.environ["NEXO_LOGIN_CHANNEL"]))
def send(kind, text=""):
    s.send(kind.encode() + b"\\n" + text.encode())
def heard():
    data = s.recv(100000)
    with open("{log}", "ab") as f:
        f.write(data + b"\\n")
    return data
while not heard().startswith(b"ready"):
    pass
{script}
time.sleep(1000)
"""


def bad_greeter(computer, script):
    file, log = computer.folder / "bad", computer.folder / "heard"
    log.touch()
    log.chmod(0o666)
    file.write_text(BAD_GREETER.format(python=sys.executable, log=log, script=script), encoding="utf-8")
    file.chmod(0o755)
    computer.start(Greeter=file)
    return lambda: log.read_bytes()


def test_only_people_are_shown(computer):
    heard = bad_greeter(computer, "")
    wait_for(lambda: b"ready" in heard(), "the start")
    assert b"Anna Nowak" in heard() and b"jan" in heard()
    for name in (b"root", b"Hidden", b"Robot", b"greeter\x1f", b"Room"):
        assert name not in heard(), name


@pytest.mark.parametrize("script", [
    'send("begin", "test")',
    'send("login", "anna"); send("begin", "test"); heard(); send("begin", "test")',
    'send("login", "anna"); heard(); send("answer", "wrong"); heard(); send("begin", "test")',
    'send("login", "root"); heard(); send("answer", "right one"); heard(); send("begin", "test")',
    'send("login", "-f\\nroot"); send("begin", "/bin/sh")',
    'send("login", "anna"); heard(); send("answer", "right one"); heard(); send("login", "root"); send("begin", "test")',
    's.send(b""); s.send(b"\\xff" * 5000); send("x" * 60000); send("begin")',
    'send("login", "anna"); heard(); send("answer", "a" * 5000); heard(); send("begin", "test")',
], ids=["begins-at-once", "begins-before-the-password", "begins-after-a-wrong-one", "root",
        "bad-names", "changes-to-root", "nonsense", "long-answer"])
def test_a_bad_login_screen_opens_nothing(computer, script):
    heard = bad_greeter(computer, script)
    wait_for(lambda: b"ready" in heard(), "the start")
    time.sleep(2)
    assert not (HOME / "anna" / "pid").exists() and not Path("/root/pid").exists(), heard()
    # What can't be understood ends the login screen, and too much of it ends all.
    assert computer.process.poll() in (None, 1), computer.output()


def test_the_session_is_one_of_the_list(computer):
    heard = bad_greeter(computer, 'send("login", "anna"); heard(); send("answer", "right one"); '
                                  'heard(); send("begin", "/bin/evil")')
    computer.session("anna")  # the usual one instead
    assert b"accepted" in heard()


def test_words_can_be_read_under_the_mouse(computer):
    """White words on a white key: the colours of the theme aren't for the coloured ground."""
    write_settings(lock_background="colour")
    computer.add_session("other", "Other", "exec sleep 1000")
    screen = computer.start().screen()
    screen.click(*FIRST)
    time.sleep(0.3)
    screen.settled()
    ground = screen.ground()
    x, y, w, h = OPTIONS
    assert len(screen.pixels(*OPTIONS)) > 1, "the words are there"
    screen.click(x + w // 2, y + h // 2)
    screen.settled()
    assert {ground, "ffffff"} <= screen.pixels(*OPTIONS), "words in the colour of the ground, on white"
    for below in (42, 84):  # the two desktops
        screen.move(x + w // 2, y + h // 2 + below)
        screen.settled()
        assert {ground, "ffffff"} <= screen.pixels(x, y + below, w, h), f"the desktop {below} pixels below"


class Locked:
    """The locked screen of somebody who is logged in, asking for the login screen."""

    def __init__(self, computer, name):
        person = pwd.getpwnam(name)
        lines = computer.session(name, "env").splitlines()
        env = dict(line.split("=", 1) for line in lines if "=" in line)
        self.log = open(computer.folder / f"lock-{name}", "wb")
        self.process = subprocess.Popen(
            [PROGRAMS / "nexo-lock", "--switch-user"], stdout=self.log, stderr=self.log, cwd="/",
            user=person.pw_uid, group=person.pw_gid, extra_groups=[], preexec_fn=no_cores,
            env={**env, "ASAN_OPTIONS": "detect_leaks=0"})

    def close(self):
        self.process.kill()
        self.process.wait(10)
        self.log.close()


@pytest.fixture
def lock(computer):
    made = []

    def start(name):
        made.append(Locked(computer, name))
        return made[-1].process

    yield start
    for one in made:
        one.close()


def test_two_people(computer, lock):
    log_in(computer.start().screen())
    anna = computer.session("anna")
    wait_for(lambda: computer.greeters() == 0, "the end of the login screen")
    locked = lock("anna")
    log_in(computer.screen(), person=SECOND)
    jan = computer.session("jan")
    assert alive(anna) and alive(jan) and locked.poll() is None, computer.output()
    shown = [computer.session(name, "env").split("DISPLAY=")[1].split()[0] for name in ("anna", "jan")]
    assert shown[0] != shown[1], "each has a server"

    # One of them leaves: the login screen is for the next one, and the other stays.
    os.kill(int(jan), signal.SIGTERM)
    screen = computer.screen()
    assert alive(anna) and locked.poll() is None
    log_in(screen)
    assert locked.wait(20) == 0, "the password at the login screen opens the locked one"
    assert computer.session("anna") == anna, "it is the same session"
    wait_for(lambda: computer.greeters() == 0, "the end of the login screen")


def test_only_one_login_screen_waits(computer, lock):
    log_in(computer.start().screen())
    computer.session("anna")
    locked = lock("anna")
    computer.screen()
    for _ in range(3):  # the lock is there already, and only asks
        assert lock("anna").wait(10) == 0, computer.output()
    time.sleep(1)
    assert computer.greeters() == 1 and locked.poll() is None


def test_a_wrong_password_leaves_it_locked(computer, lock):
    log_in(computer.start().screen())
    computer.session("anna")
    locked = lock("anna")
    screen = computer.screen()
    log_in(screen, password="wrong")
    time.sleep(1)
    assert locked.poll() is None and computer.greeters() == 1, computer.output()


def test_who_is_not_logged_in_gets_no_login_screen(computer):
    log_in(computer.start().screen())
    computer.session("anna")
    wait_for(lambda: computer.greeters() == 0, "the end of the login screen")
    script = """
import socket
door = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
door.settimeout(10)
door.connect("/run/nexo-login/door")
try:
    door.send(b"locked\\n")
    door.send(b"switch\\n")
    print(door.recv(100))
except (BrokenPipeError, ConnectionResetError):
    print(b"")
"""
    jan = pwd.getpwnam("jan")
    said = subprocess.run([sys.executable, "-I", "-c", script], user=jan.pw_uid, group=jan.pw_gid,
                          extra_groups=[], cwd="/", capture_output=True, text=True, timeout=20, check=True)
    assert said.stdout.strip() == "b''", said
    time.sleep(1)
    assert computer.greeters() == 0


def test_nonsense_at_the_door(computer):
    log_in(computer.start().screen())
    anna = pwd.getpwnam("anna")
    session = computer.session("anna")
    script = """
import socket
for _ in range(50):
    for text in (b"x" * 60000, b"", b"\\n", b"unlock\\n", b"locked", b"in\\n1001"):
        door = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        door.connect("/run/nexo-login/door")
        try:
            door.send(text)
        except OSError:
            pass
        door.close()
"""
    subprocess.run([sys.executable, "-I", "-c", script], user=anna.pw_uid, group=anna.pw_gid,
                   extra_groups=[], cwd="/", timeout=60, check=True)
    assert computer.process.poll() is None and alive(session), computer.output()
    assert computer.greeters() == 0

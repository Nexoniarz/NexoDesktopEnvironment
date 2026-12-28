# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
"""People come in with their password, as themselves, and nobody else does."""

import os
import shutil
import signal
import sys
import time
from pathlib import Path

import pytest
from conftest import PASSWORD, SCREEN, alive, wait_for

HOME = Path("/run/home")
FIRST = (SCREEN[0] // 2 - 130, SCREEN[1] // 2)  # Anna, left of jan
SECOND = (SCREEN[0] // 2 + 130, SCREEN[1] // 2)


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

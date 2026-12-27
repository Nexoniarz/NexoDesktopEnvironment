# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
"""The terminal's window, on an X server without a screen; with what the tests of NDE have."""

import os
import re
import sys
import time

import pytest

sys.path.insert(0, os.environ["NDE_TESTS"])

from conftest import Desktop, wait_for  # noqa: E402

MARGIN = 8
GROUND = "101114"  # of the dark colours


@pytest.fixture(params=["opengl", "software"])
def desk(tmp_path, request):
    yield from desktop(tmp_path, request.param)


@pytest.fixture
def plain(tmp_path):
    """For what doesn't depend on how things are drawn."""
    yield from desktop(tmp_path, "software")


def desktop(tmp_path, renderer):
    shell = tmp_path / "shell"  # says what it gets, and does what it is told
    shell.write_text("#!/bin/sh\nPS1='$ ' exec sh\n", encoding="ascii")
    shell.chmod(0o755)
    d = Desktop(tmp_path, env={"NTK_RELIEF_THEME": "dark", "SHELL": str(shell), "ENV": "",
                               "NEXO_TERMINAL_RENDERER": renderer})
    yield d
    log = d.output()
    d.close()
    assert "without OpenGL" not in log, log


def open_terminal(d, *arguments):
    d.program = d.start([os.environ["NEXO_TERMINAL"], f"--working-directory={d.tmp_path}", *arguments])
    window = wait_for(lambda: d.prop(d.root, "_NET_CLIENT_LIST"), "the window")[0]
    wait_for(lambda: d.active() == window, "it has the keyboard")
    d.window = d.dpy.create_resource_object("window", window)
    wait_for(lambda: len(d.pixels(*spot(d, 0, 0, 30, 28))) > 1, "something in it")


def corner(d):
    where = d.window.translate_coords(d.root, 0, 0)
    return -where.x, -where.y


def spot(d, x, y, w, h):
    """A part of the window on the screen, in letters; they are 9 by 18 in these tests."""
    left, top = corner(d)
    return left + MARGIN + x * 9, top + MARGIN + y * 18, w * 9, h * 18


def script(d, text, name="run"):
    path = d.tmp_path / name
    path.write_text("#!/bin/sh\n" + text, encoding="utf-8")
    path.chmod(0o755)
    return str(path)


def command(d, text):
    """Types a line for the shell."""
    names = {" ": "space", ">": "greater"}
    for ch in text:
        d.type_key(names.get(ch, ch), shift=ch == ">")
    d.type_key("Return")


def content(d, name):
    path = d.tmp_path / name
    return path.read_bytes() if path.exists() else b""


def catch(d, modes=""):
    """A program that writes all it gets into the file "got"."""
    return script(d, f"printf '{modes}ready'\nstty raw -echo\nexec cat > '{d.tmp_path}/got'\n")


def test_shows_colours_and_letters(desk):
    open_terminal(desk, "-e", script(
        desk, "printf '\\033[48;2;18;52;86m          \\033[0m\\r\\n\\033[38;2;255;0;0m██\\033[0m x'; sleep 30"))
    wait_for(lambda: desk.pixels(*spot(desk, 0, 0, 10, 1)) == {"123456"}, "a coloured ground")
    assert desk.pixels(*spot(desk, 0, 1, 2, 1)) == {"ff0000"}, "full blocks have no gaps"
    letter = desk.pixels(*spot(desk, 3, 1, 1, 1))
    assert GROUND in letter and len(letter) > 3, "a letter with smooth edges"
    assert desk.pixels(*spot(desk, 0, 5, 40, 5)) == {GROUND}


def test_shell_and_keys(desk):
    open_terminal(desk)
    command(desk, "echo hi >out")
    wait_for(lambda: content(desk, "out") == b"hi\n", "what the shell did")


def test_what_keys_send(plain):
    open_terminal(plain, "-e", catch(plain))
    for keys in (["Up"], ["Control_L", "Right"], ["F5"], ["Shift_L", "Tab"], ["Control_L", "c"],
                 ["Alt_L", "x"], ["BackSpace"], ["Control_L", "space"], ["Escape"], ["Delete"]):
        plain.keys(*keys)
    want = b"\x1b[A\x1b[1;5C\x1b[15~\x1b[Z\x03\x1bx\x7f\x00\x1b\x1b[3~"
    wait_for(lambda: len(content(plain, "got")) >= len(want), "all keys")
    assert content(plain, "got") == want


def test_selects_and_pastes(plain):
    open_terminal(plain, "-e", catch(plain, "one two-three\\r\\n\\033[?2004h"))
    x, y, _, _ = spot(plain, 5, 0, 1, 1)
    for _ in range(2):
        plain.click(x, y + 9)
    selected = plain.settled_pixels(*spot(plain, 0, 0, 20, 1)) and plain.pixels(*spot(plain, 4, 0, 9, 1))
    assert GROUND not in selected, "the whole word is marked"
    assert GROUND in plain.pixels(*spot(plain, 0, 0, 3, 1))
    plain.click(x, y + 40, 2)  # the middle button
    wait_for(lambda: content(plain, "got") == b"\x1b[200~two-three\x1b[201~", "pasted")
    for _ in range(2):
        plain.click(x, y + 9)
    wait_for(lambda: GROUND not in plain.pixels(*spot(plain, 4, 0, 9, 1)), "marked again")
    plain.keys("Control_L", "Shift_L", "c")
    plain.keys("Control_L", "Shift_L", "v")
    wait_for(lambda: content(plain, "got").count(b"two-three") == 2, "from the clipboard")
    assert content(plain, "got") == 2 * b"\x1b[200~two-three\x1b[201~"


def test_mouse_goes_to_the_program(plain):
    open_terminal(plain, "-e", catch(plain, "\\033[?1002h\\033[?1006h"))
    x, y, _, _ = spot(plain, 10, 3, 1, 1)
    plain.click(x + 4, y + 9)
    plain.click(x + 4, y + 9, 4)  # the wheel
    wait_for(lambda: content(plain, "got") == b"\x1b[<0;11;4M\x1b[<0;11;4m\x1b[<64;11;4M", "both")


def test_scrolls_back(desk):
    open_terminal(desk, "-e", script(
        desk, "printf '\\033[41m    \\033[0m'; i=0; while [ $i -lt 60 ]; do echo; i=$((i+1)); done; printf x; sleep 30"))
    wait_for(lambda: desk.pixels(*spot(desk, 0, 0, 4, 1)) == {GROUND}, "scrolled away")
    desk.keys("Shift_L", "Home")
    wait_for(lambda: desk.pixels(*spot(desk, 0, 0, 4, 1)) == {"ff6b6b"}, "the first line again")
    desk.keys("Shift_L", "End")
    wait_for(lambda: desk.pixels(*spot(desk, 0, 0, 4, 1)) == {GROUND}, "the end again")


def test_program_learns_the_size(plain):
    open_terminal(plain, "-e", script(
        plain, f"trap 'stty size > {plain.tmp_path}/size' WINCH; stty size > {plain.tmp_path}/first; echo ready;"
               " while :; do sleep 0.05; done"))
    assert wait_for(lambda: content(plain, "first"), "the size") == b"28 100\n"
    plain.window.configure(width=MARGIN * 2 + 60 * 9, height=MARGIN * 2 + 20 * 18)
    plain.dpy.sync()
    wait_for(lambda: content(plain, "size") == b"20 60\n", "the new size")


def test_tabs(plain):
    open_terminal(plain)
    top = corner(plain)[1]
    plain.keys("Control_L", "Shift_L", "t")
    # The cross and the "+" are at the right of the tabs; the terminal has nothing there.
    wait_for(lambda: plain.pixels(corner(plain)[0] + 300, top, 600, 40) != {GROUND}, "the row of tabs")
    command(plain, "touch second")
    wait_for((plain.tmp_path / "second").exists, "the second shell got it")
    plain.keys("Control_L", "Tab")
    command(plain, "exit")
    wait_for(lambda: plain.pixels(corner(plain)[0] + 300, top, 600, 40) == {GROUND}, "one is left, without the row")
    command(plain, "touch still")
    wait_for((plain.tmp_path / "still").exists, "it is the second one")


def test_ends_with_its_program(plain):
    open_terminal(plain, "-e", script(plain, "echo ready; sleep 0.5"))
    assert plain.program.wait(5) == 0


def test_programs_end_with_the_window(plain):
    open_terminal(plain, "-e", script(plain, f"echo $$ > {plain.tmp_path}/pid; echo ready; exec sleep 100"))
    pid = int(wait_for(lambda: content(plain, "pid"), "it runs"))
    plain.program.terminate()
    assert plain.program.wait(5) == 0

    def gone():
        try:
            with open(f"/proc/{pid}/stat", encoding="ascii") as f:
                return f.read().split()[2] == "Z"
        except FileNotFoundError:
            return True
    wait_for(gone, "nothing left behind")


def test_searches(plain):
    open_terminal(plain, "-e", script(plain, "echo one needle; echo; echo two needle; seq 100; sleep 30"))
    wait_for(lambda: plain.settled_pixels(*spot(plain, 0, 0, 10, 20)), "all of it")
    plain.keys("Control_L", "Shift_L", "f")
    time.sleep(0.2)
    plain.type("needle")

    def marked():
        """The row that is marked."""
        for y in range(28):
            ground = plain.pixels(*spot(plain, 4, y, 6, 1))
            if GROUND not in ground:
                return y
        return None
    first = wait_for(marked, "the last one of them")
    plain.type_key("Return")
    wait_for(lambda: marked() == first - 2, "the one before")
    plain.type_key("Escape")
    wait_for(lambda: plain.active() == plain.window.id, "the terminal has the keyboard again")


def test_menu(plain):
    open_terminal(plain, "-e", catch(plain, "word "))
    x, y, _, _ = spot(plain, 1, 0, 1, 1)
    for _ in range(2):
        plain.click(x, y + 9)
    plain.keys("Control_L", "Shift_L", "c")
    plain.click(x + 300, y + 200, 3)
    wait_for(lambda: len(plain.pixels(x + 300, y + 200, 100, 200)) > 1, "the menu")
    plain.type_key("Down")
    plain.type_key("Down")
    plain.type_key("Return")
    wait_for(lambda: content(plain, "got") == b"word", "pasted by the menu")


def test_uses_the_configuration(plain):
    (plain.tmp_path / "nexo" / "terminal.conf").write_text(
        "colours = paper\nfont-size = 22\nhistory = nonsense\n", encoding="utf-8")
    open_terminal(plain, "-e", script(plain, f"stty size > {plain.tmp_path}/size; echo ready; sleep 30"))
    left, top = corner(plain)
    assert plain.pixels(left + 300, top + 300, 50, 50) == {"f7efdc"}
    assert plain.window.get_geometry().width > 1200, "a hundred letters need more room"


def test_colours_follow_the_desktop(plain):
    plain.env.pop("NTK_RELIEF_THEME")
    plain.start_settings()
    plain.setting("Theme", ("s", "dark"))
    open_terminal(plain, "-e", script(plain, "echo ready; sleep 30"))
    left, top = corner(plain)
    wait_for(lambda: plain.pixels(left + 300, top + 300, 50, 50) == {GROUND}, "dark")
    plain.setting("Theme", ("s", "light"))
    wait_for(lambda: plain.pixels(left + 300, top + 300, 50, 50) == {"ffffff"}, "light, while it runs")


def test_fast_output_doesnt_stop_the_window(plain):
    """While a program writes without an end, keys still work."""
    open_terminal(plain, "-e", script(plain, "echo ready; exec yes"))
    start = time.monotonic()
    plain.keys("Control_L", "c")
    assert plain.program.wait(5) == 0
    assert time.monotonic() - start < 2


def test_many_programs_at_once(plain):
    """Opened and closed quickly, with output on the way: for the sanitizers."""
    open_terminal(plain, "-e", script(plain, "echo ready; exec sh"))
    for _ in range(4):
        plain.keys("Control_L", "Shift_L", "t")
        command(plain, "yes")
    time.sleep(0.5)
    for _ in range(3):
        plain.keys("Control_L", "Next")
    time.sleep(0.3)
    plain.program.terminate()
    assert plain.program.wait(5) == 0


def test_no_sound_program_is_an_error(plain):
    d = plain
    d.program = d.start([os.environ["NEXO_TERMINAL"], "-e", "/none/such"])
    assert d.program.wait(5) == 0  # the message was in the terminal, which has ended


def test_desktop_file():
    path = os.path.join(os.path.dirname(__file__), "..", "data", "org.nexodesktop.Terminal.desktop")
    with open(path, encoding="utf-8") as f:
        text = f.read()
    assert re.search(r"^StartupWMClass=nexo-terminal$", text, re.M) and "TerminalEmulator" in text


def test_unknown_option(plain):
    process = plain.start([os.environ["NEXO_TERMINAL"], "--nonsense"])
    assert process.wait(5) == 2

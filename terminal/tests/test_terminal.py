# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The terminal's window, on an X server without a screen; with what the tests of NDE have."""

import os
import re
import subprocess
import sys
import time

import pytest

sys.path.insert(0, os.environ["NDE_TESTS"])

from conftest import Desktop, wait_for  # noqa: E402
from Xlib import XK, X  # noqa: E402
from Xlib.ext import xtest  # noqa: E402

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
    configure(tmp_path)
    shell = tmp_path / "shell"  # says what it gets, and does what it is told
    shell.write_text("#!/bin/sh\nPS1='$ ' exec sh\n", encoding="ascii")
    shell.chmod(0o755)
    d = Desktop(tmp_path, env={"NTK_RELIEF_THEME": "dark", "SHELL": str(shell), "ENV": "",
                               "NEXO_TERMINAL_RENDERER": renderer})
    yield d
    log = d.output()
    d.close()
    assert "without OpenGL" not in log, log


def configure(tmp_path, *lines):
    """The options; without the menu bar the letters begin at the top."""
    (tmp_path / "nexo").mkdir(exist_ok=True)
    (tmp_path / "nexo" / "terminal.conf").write_text("\n".join(["menu-bar = no", *lines, ""]), encoding="utf-8")


def options(d):
    return dict(line.split(" = ", 1) for line in content(d, "nexo/terminal.conf").decode().splitlines() if " = " in line)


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


def after_click(d):
    """Clicks go through the window manager, and keys that follow at once overtake them."""
    time.sleep(0.1)
    left, top = corner(d)
    d.settled_pixels(left, top, 600, 400)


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
    after_click(plain)
    plain.keys("Control_L", "Shift_L", "c")
    plain.click(x + 300, y + 200, 3)
    wait_for(lambda: len(plain.pixels(x + 300, y + 200, 100, 200)) > 1, "the menu")
    plain.settled_pixels(x + 300, y + 200, 100, 200)  # it has the keyboard by then
    plain.type_key("Down")
    plain.type_key("Down")
    plain.type_key("Return")
    wait_for(lambda: content(plain, "got") == b"word", "pasted by the menu")


def test_uses_the_configuration(plain):
    configure(plain.tmp_path, "colours = paper", "font-size = 22", "history = nonsense")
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


def wait_shown(d, what="ready"):
    wait_for(lambda: len(d.pixels(*spot(d, 0, 0, len(what), 1))) > 3, "it runs")
    d.settled_pixels(*spot(d, 0, 0, 40, 10))


def has_font(name):
    return name in subprocess.run(["fc-list", ":", "family"], check=True, capture_output=True, text=True, timeout=20).stdout


@pytest.mark.skipif(not has_font("FiraCode Nerd Font Mono"), reason="no font with ligatures here")
def test_ligatures(tmp_path):
    """The font joins "==" to two long lines; without that there is a gap between them."""
    seen = []
    for on in ("yes", "no"):
        folder = tmp_path / on
        folder.mkdir()
        for d in desktop(folder, "software"):
            configure(folder, "font = FiraCode Nerd Font Mono", f"ligatures = {on}")
            open_terminal(d, "-e", script(d, "printf '== a=\\n=\\033[31m= '; sleep 30"))
            wait_shown(d, "==")
            x, y, _, high = spot(d, 0, 0, 1, 1)
            wide = (d.window.get_geometry().width - 2 * MARGIN) // 100
            high = (d.window.get_geometry().height - 2 * MARGIN) // 28
            seen.append(d.pixels(x + wide - 1, y, 2, high) != {GROUND})
            assert d.pixels(x + wide - 1, y + high, 2, high) == {GROUND}, "not over a change of colours"
    assert seen == [True, False]


@pytest.mark.skipif(not has_font("Emoji"), reason="no font with emoji here")
def test_joined_emoji(desk):
    open_terminal(desk, "-e", script(desk, "printf '\U0001f469\u200d\U0001f680\033[41m \033[0m'; sleep 30"))
    wait_for(lambda: desk.pixels(*spot(desk, 2, 0, 1, 1)) == {"ff6b6b"}, "an astronaut is as wide as one emoji")
    colours = desk.pixels(*spot(desk, 0, 0, 2, 1))
    assert any(max(bytes.fromhex(c)) - min(bytes.fromhex(c)) > 60 for c in colours), "it has colours"


def test_sixel(desk):
    open_terminal(desk, "-e", script(
        desk, "printf 'a\\n\\033Pq#1;2;100;0;0#1!36~-!36~-!36~\\033\\\\'; sleep 30"))
    wait_for(lambda: desk.pixels(*spot(desk, 1, 1, 3, 1)) == {"ff0000"}, "36 by 18 pixels in red, the cursor on the first")
    assert desk.pixels(*spot(desk, 4, 1, 4, 1)) == {GROUND}


def test_kitty_images(desk):
    open_terminal(desk, "-e", script(
        desk, "printf 'a\\n\\033_Ga=T,f=24,s=1,v=1,c=4,r=2;AP8A\\033\\\\'; sleep 2; clear; sleep 30"))
    wait_for(lambda: desk.pixels(*spot(desk, 0, 1, 4, 2)) == {"00ff00"}, "one pixel, as large as it was asked for")
    wait_for(lambda: desk.pixels(*spot(desk, 0, 1, 10, 5)) == {GROUND}, "it goes with the text")


def test_split_terminals(desk):
    open_terminal(desk)
    desk.keys("Control_L", "Shift_L", "e")
    middle = spot(desk, 50, 0, 1, 1)[0]
    left, top = corner(desk)
    border = lambda: desk.pixels(middle - 12, top + 200, 24, 1) != {GROUND}  # noqa: E731
    wait_for(border, "a border between them")
    command(desk, "stty size >right")
    rows, columns = map(int, wait_for(lambda: content(desk, "right"), "the new one has the keyboard").split())
    assert rows == 28 and 45 <= columns <= 50
    desk.keys("Control_L", "Shift_L", "o")
    time.sleep(0.2)
    command(desk, "stty size >below")
    assert int(wait_for(lambda: content(desk, "below"), "the third").split()[0]) == 13
    desk.keys("Alt_L", "Left")
    command(desk, "touch first")
    command(desk, "exit")
    wait_for(lambda: not border(), "it closed")  # what is typed before is for the one that ends
    wait_for((desk.tmp_path / "first").exists, "the left one")
    command(desk, "stty size >wide")
    rows, columns = map(int, wait_for(lambda: content(desk, "wide"), "one of the others has the keyboard").split())
    assert columns >= 99, "it has the room of the one that ended"
    desk.keys("Control_L", "Shift_L", "x")
    time.sleep(0.2)
    command(desk, "stty size >most")
    assert content(desk, "most").split()[:1] in ([b"28"], []) and wait_for(lambda: content(desk, "most"), "alone").split()[0] == b"28"


def test_border_can_be_dragged(plain):
    open_terminal(plain)
    plain.keys("Control_L", "Shift_L", "e")
    left, top = corner(plain)
    middle = left + plain.window.get_geometry().width // 2
    wait_for(lambda: plain.pixels(middle - 12, top + 200, 24, 1) != {GROUND}, "the border")
    plain.move(middle, top + 200)
    time.sleep(0.1)
    plain.press_button(True)
    for x in (100, 200, 300):
        plain.move(middle + x, top + 200)
        time.sleep(0.05)
    plain.press_button(False)
    command(plain, "stty size >small")
    assert int(wait_for(lambda: content(plain, "small"), "its size").split()[1]) < 20
    plain.click(left + 100, top + 200)
    after_click(plain)
    command(plain, "stty size >large")
    assert int(wait_for(lambda: content(plain, "large"), "a click gives the keyboard").split()[1]) > 75


def test_menu_bar(plain):
    configure(plain.tmp_path, "menu-bar = yes")
    open_terminal(plain)
    left, top = corner(plain)
    plain.click(left + 20, top + 16)
    wait_for(lambda: len(plain.pixels(left + 20, top + 50, 100, 60)) > 5, "the first menu")
    plain.type_key("Down")
    plain.type_key("Return")
    time.sleep(0.3)
    command(plain, "touch second")
    wait_for((plain.tmp_path / "second").exists, "a second tab")
    command(plain, "exit")
    time.sleep(0.3)
    command(plain, "stty size >size")
    assert wait_for(lambda: content(plain, "size"), "the first").split()[0] == b"28"
    plain.keys("Control_L", "Shift_L", "m")
    wait_for(lambda: options(plain).get("menu-bar") == "no", "it is remembered")


def test_own_shortcut(plain):
    configure(plain.tmp_path, "key.new-tab = F9", "key.copy =")
    open_terminal(plain, "-e", catch(plain))
    plain.keys("Control_L", "Shift_L", "t")  # no longer one, so the program gets it
    wait_for(lambda: content(plain, "got") == b"\x14", "Ctrl+T")
    plain.type_key("F9")
    command(plain, "touch second")
    wait_for((plain.tmp_path / "second").exists, "a second tab")


def test_asks_before_pasting_lines(plain):
    open_terminal(plain, "-e", catch(plain, "one\\r\\ntwo\\r\\n"))
    plain.keys("Control_L", "Shift_L", "a")
    plain.keys("Control_L", "Shift_L", "c")
    plain.keys("Control_L", "Shift_L", "v")
    wait_for(lambda: plain.active() != plain.window.id, "a question")
    assert content(plain, "got") == b""
    plain.type_key("Escape")
    wait_for(lambda: plain.active() == plain.window.id, "it has gone")
    plain.type("x")
    wait_for(lambda: content(plain, "got") == b"x", "nothing was pasted")
    plain.keys("Control_L", "Shift_L", "v")
    wait_for(lambda: plain.active() != plain.window.id, "a question")
    plain.type_key("Return")
    wait_for(lambda: content(plain, "got").startswith(b"xone\rtwo\r"), "pasted")


def test_program_writes_to_the_clipboard(plain):
    configure(plain.tmp_path, "program-clipboard = yes")
    open_terminal(plain, "-e", catch(plain, "\\033]52;c;aGVsbG8=\\007"))
    wait_shown(plain)
    plain.keys("Control_L", "Shift_L", "v")
    wait_for(lambda: content(plain, "got") == b"hello", "what it wrote")


def test_preferences(plain):
    configure(plain.tmp_path, "key.preferences = F9")
    open_terminal(plain)
    plain.type_key("F9")
    wait_for(lambda: len(plain.prop(plain.root, "_NET_CLIENT_LIST")) == 2, "their window")
    window = plain.dpy.create_resource_object("window", plain.active())
    wait_for(lambda: plain.active() != plain.window.id, "it has the keyboard")
    window = plain.dpy.create_resource_object("window", plain.active())
    size, where = window.get_geometry(), window.translate_coords(plain.root, 0, 0)
    left, top = -where.x, -where.y
    for page in range(6):
        plain.click(left + 20 + (size.width - 40) * (2 * page + 1) // 12, top + 36)
        plain.settled_pixels(left, top, size.width, size.height)
        assert len(plain.pixels(left + 20, top + 80, 300, 400)) > 10, f"page {page}"
    # The first shortcut: click it and press other keys.
    plain.click(left + size.width - 300, top + 124)
    time.sleep(0.2)
    plain.keys("Control_L", "F2")
    wait_for(lambda: options(plain).get("key.new-tab") == "Ctrl+F2", "it is written down")


def channels(colour):
    return tuple(bytes.fromhex(colour))


def test_picture_behind_the_letters(desk):
    (desk.tmp_path / "red.ppm").write_bytes(b"P6 40 30 255\n" + 1200 * b"\xff\x00\x00")
    configure(desk.tmp_path, "ground = picture", "opacity = 50", f"picture = {desk.tmp_path}/red.ppm")
    open_terminal(desk, "-e", script(desk, "printf '\\033[42m    \\033[0m\\n'; sleep 30"))
    (ground,) = wait_for(lambda: desk.settled_pixels(*spot(desk, 0, 5, 20, 5)) and desk.pixels(*spot(desk, 0, 5, 20, 5)), "it")
    red, green, blue = channels(ground)
    assert 0x80 < red < 0x90 and green < 0x10 and blue < 0x10, "half of each"


@pytest.mark.skipif("NEXO_COMPOSITOR" not in os.environ, reason="no compositor to test with")
def test_see_through(tmp_path):
    for d in desktop(tmp_path, "opengl"):
        configure(tmp_path, "ground = see-through", "opacity = 50")
        d.start([os.environ["NEXO_COMPOSITOR"]])
        wait_for(lambda: d.dpy.get_selection_owner(d.dpy.intern_atom("_NET_WM_CM_S0")), "the compositor")
        behind = d.root.create_window(0, 0, 1280, 800, 0, 0, background_pixel=0xFF0000, override_redirect=1)
        behind.map()
        behind.configure(stack_mode=1)
        open_terminal(d, "-e", script(d, "printf '\\033[42m    \\033[0m\\n'; sleep 30"))

        def half_of_each():
            red, green, blue = channels(next(iter(ground))) if len(ground := d.pixels(*spot(d, 0, 5, 20, 5))) == 1 else (0, 0, 0)
            return 0x80 < red < 0x90 and green < 0x10 and blue < 0x10
        wait_for(half_of_each, "the window below shines through")
        assert d.pixels(*spot(d, 0, 0, 4, 1)) == {"5fd38a"}, "what a program coloured isn't see-through"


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


def test_opens_files_that_are_shown(desk):
    """Ctrl and a click on the name of a file that is there, also one with a space."""
    folder = desk.tmp_path / "bin"
    folder.mkdir()
    (folder / "xdg-open").write_text(f'#!/bin/sh\nprintf %s "$1" > "{desk.tmp_path}/opened"\n', encoding="utf-8")
    (folder / "xdg-open").chmod(0o755)
    desk.env["PATH"] = f"{folder}:{desk.env['PATH']}"
    (desk.tmp_path / "my file.png").write_bytes(b"")
    open_terminal(desk, "-e", script(desk, "printf 'my file.png\r\nno-file.png'; sleep 30"))
    control = desk.dpy.keysym_to_keycode(XK.string_to_keysym("Control_L"))
    xtest.fake_input(desk.dpy, X.KeyPress, control)
    try:
        for line in (1, 0):  # the one that isn't there first
            x, y, _, _ = spot(desk, 5, line, 1, 1)
            desk.click(x + 2, y + 9)
            time.sleep(0.2)
            assert line == 0 or not content(desk, "opened"), "only what is there"
    finally:
        xtest.fake_input(desk.dpy, X.KeyRelease, control)
        desk.dpy.sync()
    wait_for(lambda: content(desk, "opened").decode() == str(desk.tmp_path / "my file.png"), "the file")

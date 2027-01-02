# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The calculator. What it calculates is in its unit tests; here are the window and its pages."""

import os
import subprocess
import time

import pytest
from conftest import Desktop, wait_for
from Xlib import X, display

PROGRAM = os.environ["NEXO_CALCULATOR"]
PAD, GAP, LINE, BAR, WIDTH, HEIGHT = 12, 8, 36, 52, 760, 680
ENTRY = BAR + GAP + LINE + GAP  # its upper edge on the first two pages


@pytest.fixture
def desk(tmp_path):
    d = Desktop(tmp_path, env={"NTK_RELIEF_THEME": "dark"})
    yield d
    d.close()


def start(d):
    before = d.prop(d.root, "_NET_CLIENT_LIST") or []
    d.program = d.start([PROGRAM])
    window = wait_for(lambda: [w for w in d.prop(d.root, "_NET_CLIENT_LIST") or [] if w not in before], "the window")[0]
    wait_for(lambda: d.active() == window, "it has the keyboard")
    d.window = d.dpy.create_resource_object("window", window)


def end(d):
    d.keys("Control_L", "w")
    assert d.program.wait(5) == 0
    return (d.tmp_path / "nexo/calculator.conf").read_text(encoding="utf-8")


def click(d, x, y):
    p = d.window.translate_coords(d.root, 0, 0)
    d.click(-p.x + x, -p.y + y)


def copied(d):
    """What Ctrl+C with nothing chosen puts on the clipboard: the result."""
    d.keys("Control_L", "c")
    dpy = display.Display(d.display)
    try:
        w = dpy.screen().root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
        prop = dpy.intern_atom("PASTED")
        time.sleep(0.05)
        w.convert_selection(dpy.intern_atom("CLIPBOARD"), dpy.intern_atom("UTF8_STRING"), prop, X.CurrentTime)
        dpy.flush()
        until = time.monotonic() + 5
        while time.monotonic() < until:
            if dpy.pending_events():
                e = dpy.next_event()
                if e.type == X.SelectionNotify:
                    return None if e.property == X.NONE else w.get_full_property(prop, X.AnyPropertyType).value.decode()
            time.sleep(0.01)
        return None
    finally:
        dpy.close()


def result_is(d, expected):
    wait_for(lambda: copied(d) == expected, f"the result {expected}")


def test_keyboard(desk):
    start(desk)
    desk.type("2+3*4")
    result_is(desk, "14")  # already without Enter
    desk.type_key("Return")
    result_is(desk, "14")
    desk.type("*2")  # goes on with the result
    desk.type_key("Return")
    result_is(desk, "28")
    desk.type("7")  # begins anew
    result_is(desk, "7")
    desk.type_key("Escape")
    desk.type("a=5")
    desk.type_key("Return")
    desk.type("a^2+ans")
    desk.type_key("Return")
    result_is(desk, "30")
    desk.type("sin(30)")  # degrees at first
    result_is(desk, "0.5")


def test_keys_on_screen(desk):
    start(desk)
    keys_left, keys_top = PAD, ENTRY + 46 + 74 + GAP
    keys_width, keys_height = WIDTH - 2 * PAD - 250 - PAD, HEIGHT - PAD - keys_top

    def press(column, row):
        click(desk, keys_left + int((column + 0.5) * (keys_width + 5) / 9) - 2, keys_top + int((row + 0.5) * (keys_height + 5) / 5) - 2)
    for column, row in ((5, 1), (8, 2), (6, 1), (7, 4)):  # 7 × 8 =
        press(column, row)
    result_is(desk, "56")
    press(4, 2)  # x²
    result_is(desk, "3136")
    press(8, 0)  # takes it away again
    result_is(desk, "56")
    press(7, 0)
    desk.type("1")
    result_is(desk, "1")
    # What was calculated is at the right: the upper half has the calculation, the lower one the result.
    click(desk, WIDTH - PAD - 100, BAR + GAP + 40)
    result_is(desk, "156")
    click(desk, WIDTH - PAD - 100, BAR + GAP + 12)
    result_is(desk, "56")


def test_programmer(desk):
    start(desk)
    desk.keys("Control_L", "2")
    lines = ENTRY + 46 + 2 + 20 + 2
    desk.type("255")
    result_is(desk, "255")
    click(desk, 200, lines + 14)  # base 16
    result_is(desk, "FF")
    desk.type("+1")
    result_is(desk, "100")
    click(desk, 200, lines + 28 + 14)
    result_is(desk, "256")
    bits = lines + 4 * 28 + GAP
    click(desk, WIDTH - PAD - 25, bits + 3 * 34 + 8)  # the last bit
    result_is(desk, "257")
    click(desk, PAD + 315, BAR + GAP + 18)  # 8 bits
    result_is(desk, "1")
    text = end(desk)
    assert "page=1\n" in text and "bits=8\n" in text and "base=10\n" in text


def test_graph(desk):
    start(desk)
    desk.keys("Control_L", "3")
    p = desk.window.translate_coords(desk.root, 0, 0)
    left, top = PAD + 228 + PAD, BAR + GAP
    width, height = WIDTH - left - PAD, HEIGHT - PAD - top
    blue = "1d8cf0"

    def curve(x, y):
        return blue in desk.pixels(-p.x + x - 3, -p.y + y - 3, 7, 7)
    middle_x, middle_y = left + width // 2, top + height // 2
    time.sleep(0.2)
    desk.type("x^2")
    wait_for(lambda: curve(middle_x + 40, middle_y - 40), "x² at 1")
    assert curve(middle_x - 80, middle_y - 160) and not curve(middle_x - 80, middle_y + 100)
    desk.type_key("Return")  # a second one
    desk.type("-2")
    orange = "f"

    def second():
        return any(c.startswith(orange) and c != "ffffff" for c in desk.pixels(-p.x + middle_x + 60, -p.y + middle_y + 77, 7, 7))
    wait_for(second, "-2 in another colour")
    click(desk, PAD + 14, top + 18)  # its colour hides the first one
    wait_for(lambda: not curve(middle_x + 40, middle_y - 40), "hidden")
    text = end(desk)
    assert "hidden-function=x^2\nfunction=-2\n" in text
    start(desk)  # they are there again
    p = desk.window.translate_coords(desk.root, 0, 0)
    wait_for(second, "-2 from the options")
    assert not curve(middle_x + 40, middle_y - 40)
    click(desk, PAD + 14, top + 18)
    wait_for(lambda: curve(middle_x + 40, middle_y - 40), "shown again")
    click(desk, PAD + 228 - 14, top + 18 + 44)
    wait_for(lambda: not second(), "removed")
    text = end(desk)
    assert "function=x^2\n" in text and "-2" not in text


def test_many_functions(desk):
    folder = desk.tmp_path / "nexo"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "calculator.conf").write_text("page=2\n" + "".join(f"function=x+{i}\n" for i in range(40)), encoding="utf-8")
    start(desk)
    assert end(desk).count("function=") == 24


def test_history_in_a_small_window(desk):
    start(desk)
    desk.window.configure(width=500, height=620)
    wait_for(lambda: desk.window.get_geometry().width == 500, "a small window")
    desk.type("7*8")
    desk.type_key("Return")
    desk.type_key("Escape")
    desk.keys("Control_L", "h")
    time.sleep(0.2)
    click(desk, 300, ENTRY + 46 + 74 + GAP + 12)  # the calculation, in place of the keys
    result_is(desk, "56")
    assert "history=1\n" in end(desk), "that is for windows with room"


def test_wrong_options_and_smallest_window(desk):
    folder = desk.tmp_path / "nexo"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "calculator.conf").write_text("page=99\nangle=-4\nbase=7\nbits=0\nunits=none\nfunction9=x\nfunction=x\nfunction=)(\n", encoding="utf-8")
    start(desk)
    for page in "1234":
        desk.keys("Control_L", page)
        desk.window.configure(width=460, height=560)
        desk.dpy.sync()
        time.sleep(0.1)
        desk.window.configure(width=1100, height=700)
        desk.dpy.sync()
    desk.keys("Control_L", "4")
    text = end(desk)
    assert "page=3\n" in text and "base=10\n" in text and "bits=64\n" in text and "units=length\n" in text


def test_without_window():
    def run(*args):
        return subprocess.run([PROGRAM, *args], capture_output=True, text=True, timeout=10, check=False,
                              env={**os.environ, "LC_ALL": "C.UTF-8", "DISPLAY": ""})
    assert run("--evaluate", "0.1+0.2").stdout == "0.3\n"
    wrong = run("--evaluate", "1/0")
    assert wrong.returncode == 1 and wrong.stdout == "" and "Division by zero" in wrong.stderr
    assert run("--evaluate").returncode == 2 and run("--nonsense").returncode == 2
    assert "--evaluate" in run("--help").stdout

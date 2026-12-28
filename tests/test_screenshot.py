# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
"""Pictures of the screen: the file, the clipboard and the notification."""

import os
import struct
import subprocess
import zlib

import pytest
from conftest import SCREEN, TIMEOUT, Desktop, wait_for
from Xlib import X, Xatom

PROGRAM = os.environ["NEXO_SCREENSHOT"]
WORK = "336699"  # the window of the tests


@pytest.fixture
def desk(tmp_path):
    d = Desktop(tmp_path)
    yield d
    d.close()


def read_png(path):
    """Width, height, and a function that gives the colour at a place."""
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    at, packed, head = 8, b"", None
    while at < len(data):
        length, kind = struct.unpack_from(">I4s", data, at)
        body = data[at + 8:at + 8 + length]
        head = struct.unpack(">IIBBBBB", body) if kind == b"IHDR" else head
        packed += body if kind == b"IDAT" else b""
        at += 12 + length
    width, height, depth, colours = head[:4]
    assert (depth, colours) == (8, 2)
    raw, step, rows = zlib.decompress(packed), width * 3, [bytes(width * 3)]
    for y in range(height):
        kind, line = raw[y * (step + 1)], bytearray(raw[y * (step + 1) + 1:(y + 1) * (step + 1)])
        above = rows[-1]
        for i in range(step):
            a, b, c = (line[i - 3], above[i], above[i - 3]) if i >= 3 else (0, above[i], 0)
            nearest = min((a, b, c), key=lambda v: abs(a + b - c - v))  # noqa: B023 - used at once
            line[i] = (line[i] + (0, a, b, (a + b) // 2, nearest)[kind]) & 0xFF
        rows.append(bytes(line))
    return width, height, lambda x, y: rows[y + 1][x * 3:x * 3 + 3].hex()


def shoot(d, *options):
    d.program = d.start([PROGRAM, *options])
    return d.program


def has_clipboard(d):
    return d.dpy.get_selection_owner(d.dpy.intern_atom("CLIPBOARD")) != X.NONE


def ask_clipboard(d, target, kind):
    """What the clipboard has as this target, as a program that pastes asks for it."""
    window = d.root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
    place = d.dpy.intern_atom("PLACE")
    window.convert_selection(d.dpy.intern_atom("CLIPBOARD"), d.dpy.intern_atom(target), place, X.CurrentTime)
    event = wait_for(lambda: d.dpy.pending_events() and d.dpy.next_event(), "an answer")
    while event.type != X.SelectionNotify:
        event = wait_for(lambda: d.dpy.pending_events() and d.dpy.next_event(), "an answer")
    return window.get_full_property(place, kind) if event.property != X.NONE else None


def test_screen(desk):
    window = desk.window()
    place = desk.root.translate_coords(window, 0, 0)
    program = shoot(desk, "--screen")
    folder = desk.tmp_path / "Pictures/Screenshots"
    wait_for(lambda: has_clipboard(desk), "the picture on the clipboard")
    files = list(folder.iterdir())
    assert len(files) == 1 and files[0].name.startswith("Screenshot 20") and files[0].suffix == ".png"
    width, height, colour = read_png(files[0])
    assert (width, height) == SCREEN
    assert colour(-place.x + 5 if place.x < 0 else place.x + 5, abs(place.y) + 5) == WORK
    targets = ask_clipboard(desk, "TARGETS", Xatom.ATOM).value
    png = desk.dpy.intern_atom("image/png")
    assert png in targets
    assert bytes(ask_clipboard(desk, "image/png", png).value) == files[0].read_bytes()
    assert ask_clipboard(desk, "UTF8_STRING", X.AnyPropertyType) is None, "it is no text"
    assert program.poll() is None, "it has the clipboard"
    window.set_selection_owner(desk.dpy.intern_atom("CLIPBOARD"), X.CurrentTime)
    desk.dpy.sync()
    assert program.wait(TIMEOUT) == 0, "not needed any more"


def test_window(desk):
    window = desk.window()
    wait_for(lambda: desk.active() == window.id, "it is active")
    file = desk.tmp_path / "window ż.png"
    shoot(desk, "--window", f"--output={file}")
    wait_for(lambda: has_clipboard(desk), "the picture")
    width, height, colour = read_png(file)
    own = window.get_geometry()
    assert own.width <= width < own.width + 40 and own.height < height < own.height + 60, "with its frame"
    assert colour(width // 2, height // 2) == WORK


def test_area(desk):
    window = desk.window()
    place = desk.root.translate_coords(window, 0, 0)
    left, top = abs(place.x) + 10, abs(place.y) + 10
    file = desk.tmp_path / "area.png"
    shoot(desk, "--area", f"--output={file}")
    wait_for(lambda: desk.pixels(left, top, 1, 1) != {WORK}, "the darker screen")
    desk.settled_pixels(0, 0, 200, 200)
    desk.move(left + 30, top + 40)  # from the lower right to the upper left
    desk.press_button(True)
    desk.move(left + 10, top + 5)
    desk.move(left, top)
    desk.press_button(False)
    wait_for(lambda: has_clipboard(desk), "the picture")
    width, height, colour = read_png(file)
    assert (width, height) == (30, 40)
    assert colour(0, 0) == colour(29, 39) == WORK, "as bright as it was"


def test_no_area(desk):
    file = desk.tmp_path / "none.png"
    program = shoot(desk, "--area", f"--output={file}")
    wait_for(lambda: desk.pixels(0, 0, SCREEN[0], 60) != {"000000"}, "the text on the screen")
    desk.settled_pixels(0, 0, 200, 200)
    desk.type_key("Escape")
    assert program.wait(TIMEOUT) == 1
    assert not file.exists() and not has_clipboard(desk)


def test_notification(desk):
    desk.start_notify()
    notify = desk.program
    shoot(desk, f"--output={desk.tmp_path}/a.png")
    wait_for(lambda: len(desk.popups()) == 1, "it says so")
    assert notify.poll() is None


@pytest.mark.parametrize("option", ["--delay=61", "--delay=-1", "--delay=", "--delay=1x", "--output=", "--what"])
def test_wrong_options(desk, option):
    done = subprocess.run([PROGRAM, option], env=desk.env, capture_output=True, text=True, timeout=TIMEOUT, check=False)
    assert done.returncode == 2 and option in done.stderr


def test_unwritable(desk):
    done = subprocess.run([PROGRAM, "--output=/nonexistent/a.png"], env=desk.env, capture_output=True, text=True,
                          timeout=TIMEOUT, check=False)
    assert done.returncode == 1 and "/nonexistent/a.png" in done.stderr and not has_clipboard(desk)

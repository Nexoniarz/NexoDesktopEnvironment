# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""Pictures of the screen: the file, the clipboard and the notification."""

import os
import struct
import subprocess
import time
import zlib
from pathlib import Path

import pytest
from test_taskbar import menus, still_menus
from conftest import SCREEN, TIMEOUT, Desktop, wait_for
from Xlib import XK, X, Xatom
from Xlib.ext import xtest

PROGRAM = os.environ["NEXO_SCREENSHOT"]
WORK = "336699"  # the window of the tests


@pytest.fixture
def desk(tmp_path):
    # For the key of the window manager.
    d = Desktop(tmp_path, env={"PATH": f"{Path(PROGRAM).parent}:{os.environ['PATH']}"})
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


@pytest.mark.parametrize("show, options, window", [("never", [], False), ("always", ["--screen"], True), ("usual", ["--screen"], False),
                                                   ("never", ["--edit"], True)])
def test_shown_or_not(desk, show, options, window):
    """The user's choice for the keys; an option that says so wins."""
    desk.start_settings()
    desk.setting("ScreenshotShow", ("s", show))
    shoot(desk, *options)
    if window:
        wait_for(lambda: desk.active() not in (None, 0), "the window")
        assert desk.program.poll() is None
    else:
        wait_for(lambda: has_clipboard(desk), "the picture")
        assert desk.active() in (None, 0)


def test_waits_as_chosen(desk):
    desk.start_settings()
    desk.setting("ScreenshotDelay", ("u", 1))
    before = time.monotonic()
    shoot(desk, "--screen")
    wait_for(lambda: has_clipboard(desk), "the picture")
    assert time.monotonic() - before >= 1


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


class Part:
    """nexo-screenshot --area, with a rectangle of 30 x 40 drawn into the window of the tests."""
    def __init__(self, desk, *options):
        self.desk = desk
        self.window = desk.window()
        place = desk.root.translate_coords(self.window, 0, 0)
        self.left, self.top = abs(place.x) + 10, abs(place.y) + 10
        self.file = desk.tmp_path / "area.png"
        desk.move(2, 2)  # the window below the pointer is as bright as it was
        self.program = shoot(desk, "--area", f"--output={self.file}", *options)
        wait_for(lambda: desk.pixels(self.left, self.top, 1, 1) != {WORK}, "the darker screen")
        desk.settled_pixels(0, 0, 200, 200)
        self.drag((30, 40), (10, 5), (0, 0))  # from the lower right to the upper left

    def drag(self, start, *points):
        self.desk.move(self.left + start[0], self.top + start[1])
        self.desk.press_button(True)
        for x, y in points:
            self.desk.move(self.left + x, self.top + y)
        self.desk.press_button(False)
        time.sleep(0.2)

    def size(self):
        wait_for(lambda: has_clipboard(self.desk), "the picture")
        return read_png(self.file)[:2]


def test_area(desk):
    """It is taken when the user says so, and is as bright as it was."""
    part = Part(desk)
    time.sleep(0.5)
    assert part.program.poll() is None and not part.file.exists(), "nothing is taken yet"
    desk.type_key("Return")
    assert part.size() == (30, 40)
    _, _, colour = read_png(part.file)
    assert colour(0, 0) == colour(29, 39) == WORK, "as bright as it was"


def test_area_is_changed(desk):
    """Larger by its edge, moved by its middle and with the arrows, and begun again."""
    part = Part(desk)
    part.drag((0, 20), (-20, 20))  # the left edge: 50 x 40
    desk.click(part.left + 5, part.top + 20, number=3)  # away with it
    time.sleep(0.2)
    part.drag((10, 10), (20, 30), (110, 90))
    part.drag((110, 90), (120, 100))  # the corner: 110 x 90
    part.drag((60, 50), (70, 60))  # moved
    desk.type_key("Left")
    desk.type_key("Return")
    assert part.size() == (110, 90)


def test_area_with_a_double_click(desk):
    part = Part(desk)
    part.drag((30, 40), (130, 140))
    for _ in range(2):
        desk.click(part.left + 60, part.top + 70)
    assert part.size() == (130, 140)


def test_area_of_a_window(desk):
    """A click takes the window there, with its frame."""
    window = desk.window()
    own = window.get_geometry()
    place = desk.root.translate_coords(window, 0, 0)
    file = desk.tmp_path / "window.png"
    desk.move(2, 2)
    shoot(desk, "--area", f"--output={file}")
    x, y = abs(place.x) + 20, abs(place.y) + 20
    wait_for(lambda: desk.pixels(x, y, 1, 1) != {WORK}, "the darker screen")
    desk.click(x, y)
    time.sleep(0.3)
    desk.type_key("Return")
    wait_for(lambda: has_clipboard(desk), "the picture")
    width, height, colour = read_png(file)
    assert own.width <= width < own.width + 40 and own.height < height < own.height + 60
    assert colour(width // 2, height // 2) == WORK


def test_area_at_once(desk):
    """As the user may have it in the settings: letting go takes it."""
    desk.start_settings()
    desk.setting("ScreenshotAdjust", ("b", False))
    assert Part(desk).size() == (30, 40)


def test_area_later(desk):
    """With the delay the place is taken as it is then, without the number that counts."""
    part = Part(desk)
    part.drag((30, 40), (330, 140))
    row = part.top + 140 + 12 + 32 + 12 + 8 + 18
    wait_for(lambda: len(desk.pixels(part.left, row - 18, 300, 36)) > 3, "the keys")
    keys = [x for x in range(SCREEN[0]) if desk.pixels(x, row - 24, 1, 1) != desk.pixels(0, row - 24, 1, 1)]
    desk.click(keys[0] + 8 + 90, row)  # the second: 3 seconds
    time.sleep(0.2)
    before = time.monotonic()
    desk.type_key("Return")
    wait_for(lambda: desk.pixels(part.left, part.top, 1, 1) == {WORK}, "the screen as it is")
    part.window.change_attributes(background_pixel=0x993366)
    part.window.clear_area(0, 0, 0, 0)
    desk.dpy.sync()
    wait_for(lambda: has_clipboard(desk), "the picture")
    assert time.monotonic() - before >= 2.9
    _, _, colour = read_png(part.file)
    assert colour(5, 5) == "993366"


def test_area_with_an_open_menu(desk):
    """A menu of a program has the pointer. It is in the picture, and closes for the choice."""
    desk.start_taskbar()
    time.sleep(0.5)
    desk.click(SCREEN[0] // 2, SCREEN[1] - 24, number=3)
    menu = lambda: [w for w in desk.root.query_tree().children  # noqa: E731
                    if (a := w.get_attributes()).override_redirect and a.map_state == X.IsViewable
                    and a.win_class == X.InputOutput and w.get_geometry().height > 60]
    wait_for(lambda: len(menu()) == 1, "the menu")
    place = menu()[0].get_geometry()
    before = desk.pixels(place.x + 5, place.y + 60, 1, 1)
    file = desk.tmp_path / "menu.png"
    codes = [desk.dpy.keysym_to_keycode(XK.string_to_keysym(name)) for name in ("Shift_L", "Print")]
    for code in codes:
        xtest.fake_input(desk.dpy, X.KeyPress, code)
    desk.dpy.sync()
    time.sleep(0.05)  # as fingers do
    for code in codes:
        xtest.fake_input(desk.dpy, X.KeyRelease, code)
    desk.dpy.sync()
    darker = {"".join(f"{int(c[i:i + 2], 16) * 2 // 5:02x}" for i in (0, 2, 4)) for c in before}
    wait_for(lambda: desk.pixels(place.x + 5, place.y + 60, 1, 1) == darker, f"the darker menu, {darker}")
    assert not [w for w in menu() if w.get_geometry().height < SCREEN[1]], "the menu itself is gone"
    time.sleep(0.2)
    desk.type_key("Return")
    wait_for(lambda: has_clipboard(desk), "the picture")
    file = next(desk.tmp_path.rglob("*.png"))
    _, _, colour = read_png(file)
    assert colour(place.x + 5, place.y + 60) in before, "the menu is in it"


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


# --- the window to draw in -----------------------------------------------------------

SIDE, BAR, FOOT = 56, 56, 30  # around the picture, as in editor.cpp
RED = "e5383b"
GROUND = "204060"


def write_png(path, width, height, rows=None):
    """In one colour, or with these bytes."""
    rows = rows or bytes.fromhex(GROUND) * (width * height)
    raw = b"".join(b"\0" + rows[y * width * 3:(y + 1) * width * 3] for y in range(height))
    parts = ((b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)), (b"IDAT", zlib.compress(raw, 1)), (b"IEND", b""))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + b"".join(struct.pack(">I", len(b)) + k + b + struct.pack(">I", zlib.crc32(k + b)) for k, b in parts))


class Editor:
    """Its window with a small picture, which is seen in its own size in the middle."""

    def __init__(self, desk, width=300, height=200):
        self.desk, self.size = desk, (width, height)
        self.file = desk.tmp_path / "old.png"
        write_png(self.file, width, height)
        self.program = shoot(desk, f"--edit={self.file}")
        self.find()

    def find(self):
        d = self.desk
        self.window = d.dpy.create_resource_object("window", wait_for(lambda: d.prop(d.root, "_NET_CLIENT_LIST"), "its window")[0])
        wait_for(lambda: d.active() == self.window.id, "it is active")
        d.settled_pixels(0, 0, *SCREEN)

    def title(self):
        self.desk.dpy.sync()
        return self.window.get_full_property(self.desk.dpy.intern_atom("_NET_WM_NAME"), X.AnyPropertyType).value.decode()

    def at(self, x, y):
        """Where this pixel of the picture is on the screen."""
        own, place = self.window.get_geometry(), self.desk.root.translate_coords(self.window, 0, 0)
        left = SIDE + (own.width - SIDE - self.size[0]) // 2
        top = BAR + (own.height - BAR - FOOT - self.size[1]) // 2
        return abs(place.x) + left + x, abs(place.y) + top + y

    def drag(self, *points):
        self.desk.move(*self.at(*points[0]))
        self.desk.press_button(True)
        for point in points[1:]:
            self.desk.move(*self.at(*point))
        self.desk.press_button(False)
        self.desk.settled_pixels(0, 0, *SCREEN)

    def colour(self, x, y):
        return next(iter(self.desk.pixels(*self.at(x, y), 1, 1)))

    def copied(self):
        """Presses Ctrl+C, and reads what is on the clipboard then."""
        before = self.desk.dpy.get_selection_owner(self.desk.dpy.intern_atom("CLIPBOARD"))
        self.desk.keys("Control_L", "c")
        wait_for(lambda: self.desk.dpy.get_selection_owner(self.desk.dpy.intern_atom("CLIPBOARD")) not in (X.NONE, before), "a new clipboard")
        path = self.desk.tmp_path / "copied.png"
        path.write_bytes(bytes(ask_clipboard(self.desk, "image/png", self.desk.dpy.intern_atom("image/png")).value))
        return read_png(path)


def test_opens_with_the_screen(desk):
    window = desk.window()
    place = desk.root.translate_coords(window, 0, 0)
    program = shoot(desk)
    wait_for(lambda: len(desk.prop(desk.root, "_NET_CLIENT_LIST") or []) == 2, "the window to draw in")
    wait_for(lambda: desk.active() != window.id, "it is active")
    desk.settled_pixels(0, 0, *SCREEN)
    assert not (desk.tmp_path / "Pictures/Screenshots").exists(), "it isn't saved by itself"
    desk.keys("Control_L", "s")
    folder = desk.tmp_path / "Pictures/Screenshots"
    file = wait_for(lambda: folder.exists() and next((f for f in folder.iterdir() if f.stat().st_size), None), "a file")
    desk.settled_pixels(0, 0, *SCREEN)
    width, height, colour = read_png(file)
    assert (width, height) == SCREEN and colour(abs(place.x) + 5, abs(place.y) + 5) == WORK
    desk.type_key("Escape")
    assert program.wait(TIMEOUT) == 0, "nothing was copied that it would have to wait for"


def test_draw_move_and_undo(desk):
    editor = Editor(desk)
    desk.type_key("4")  # a line
    editor.drag((50, 50), (150, 50))
    assert editor.colour(100, 50) == RED and editor.colour(100, 70) == GROUND and editor.title().startswith("old.png *")
    desk.type_key("1")
    editor.drag((100, 50), (100, 75), (100, 100))
    assert editor.colour(120, 100) == RED and editor.colour(120, 50) == GROUND
    desk.keys("Control_L", "z")
    wait_for(lambda: editor.colour(120, 50) == RED, "it is back")
    desk.keys("Control_L", "y")
    wait_for(lambda: editor.colour(120, 100) == RED, "it is moved again")
    width, height, colour = editor.copied()
    assert (width, height) == editor.size and colour(120, 100) == RED and colour(120, 50) == GROUND
    desk.keys("Control_L", "s")
    copied = (desk.tmp_path / "copied.png").read_bytes()
    wait_for(lambda: editor.file.read_bytes() == copied, "it is saved")
    assert not list(desk.tmp_path.glob(".nexo-screenshot-*")), "nothing is left beside it"


def test_choose_a_part(desk):
    editor = Editor(desk)
    desk.type_key("6")  # a rectangle
    editor.drag((100, 80), (200, 160))
    desk.type_key("1")
    editor.drag((90, 70), (130, 120))
    width, height, colour = editor.copied()
    assert (width, height) == (40, 50) and colour(30, 10) == RED and colour(2, 2) == GROUND, "only the part"
    desk.type_key("Return")
    editor.size = (40, 50)
    wait_for(lambda: editor.colour(30, 10) == RED, "it is cut")
    assert editor.copied()[:2] == (40, 50)


def picture_menu(e, number):
    """Chooses a line of the menu for the whole picture, which has eleven."""
    d = e.desk
    place = d.root.translate_coords(e.window, 0, 0)
    d.click(abs(place.x) + 328, abs(place.y) + BAR // 2)
    x, y, _, h = still_menus(d, 1)[0]
    d.click(x + 40, y + int(h * (number + 0.5) / 11))
    wait_for(lambda: not menus(d), "the menu is gone")
    d.settled_pixels(0, 0, *SCREEN)


def test_change_the_size_of_a_shape(desk):
    e = Editor(desk)
    plain = e.colour(100, 60)
    desk.type_key("6")
    e.drag((40, 40), (80, 70))
    desk.type_key("1")
    desk.click(*e.at(60, 40))
    e.drag((80, 70), (90, 80), (160, 120))
    assert e.colour(100, 120) == RED and e.colour(60, 70) == plain, "its corner was pulled"
    desk.type_key("Down", shift=True)
    desk.settled_pixels(0, 0, *SCREEN)
    assert e.colour(100, 130) == RED and e.colour(100, 120) == plain, "moved by a key"


def test_shapes_after_the_picture_is_cut(desk):
    """They can still be removed, and what was below them is there."""
    e = Editor(desk)
    desk.type_key("4")
    e.drag((50, 100), (250, 100))
    desk.type_key("1")
    e.drag((20, 20), (150, 150), (280, 180))
    desk.type_key("Return")
    desk.settled_pixels(0, 0, *SCREEN)
    e.size = (260, 160)
    assert e.colour(130, 80) == RED
    desk.click(*e.at(130, 80))
    desk.type_key("Delete")
    desk.settled_pixels(0, 0, *SCREEN)
    assert e.colour(130, 80) != RED


def test_take_a_colour(desk):
    e = Editor(desk)
    plain = e.colour(10, 10)
    desk.type_key("6")
    e.drag((40, 40), (80, 70))
    desk.type_key("i")
    desk.click(*e.at(10, 10))
    e.drag((40, 40), (80, 70))  # with the tool from before, in the colour of the picture
    assert e.colour(60, 40) == plain


def test_changes_of_the_whole_picture(desk):
    e = Editor(desk)
    plain = e.colour(10, 10)
    picture_menu(e, 6)
    grey = e.colour(10, 10)
    assert grey != plain and len({grey[i:i + 2] for i in (0, 2, 4)}) == 1
    desk.keys("Control_L", "z")
    desk.settled_pixels(0, 0, *SCREEN)
    picture_menu(e, 5)
    own = e.window.id
    wait_for(lambda: desk.active() not in (own, None, 0), "the sliders")
    for _ in range(5):
        desk.type_key("Right")
    wait_for(lambda: e.colour(290, 190) not in (plain, grey), "one sees it at once")
    desk.type_key("Escape")
    wait_for(lambda: desk.active() == own, "closed")
    wait_for(lambda: e.colour(290, 190) == plain, "as it was")
    picture_menu(e, 4)
    wait_for(lambda: desk.active() not in (own, None, 0), "the size")
    desk.keys("Control_L", "a")
    desk.type("150")
    desk.type_key("Return")
    wait_for(lambda: desk.active() == own, "closed")
    desk.settled_pixels(0, 0, *SCREEN)
    assert e.copied()[:2] == (150, 100), "the height goes with it"


def test_text(desk):
    editor = Editor(desk)
    desk.type_key("8")
    desk.click(*editor.at(50, 50))
    desk.settled_pixels(0, 0, *SCREEN)
    desk.type("hi14")  # numbers choose no tools while one writes
    desk.type_key("Return")
    desk.settled_pixels(0, 0, *SCREEN)
    _, _, colour = editor.copied()
    assert any(colour(x, y) == RED for x in range(50, 120) for y in range(50, 90))


def test_asks_before_it_is_lost(desk):
    editor = Editor(desk)
    desk.type_key("4")
    editor.drag((50, 50), (150, 50))
    desk.keys("Control_L", "w")
    wait_for(lambda: len(desk.prop(desk.root, "_NET_CLIENT_LIST")) == 2, "a question")
    desk.settled_pixels(0, 0, *SCREEN)
    desk.type_key("Escape")
    wait_for(lambda: len(desk.prop(desk.root, "_NET_CLIENT_LIST")) == 1, "it stays")
    assert editor.program.poll() is None and read_png(editor.file)[2](100, 50) == GROUND


def test_clipboard_outlives_the_window(desk):
    editor = Editor(desk)
    editor.copied()
    desk.keys("Control_L", "w")
    wait_for(lambda: not desk.prop(desk.root, "_NET_CLIENT_LIST"), "the window is gone")
    assert editor.program.poll() is None
    assert ask_clipboard(desk, "image/png", desk.dpy.intern_atom("image/png")) is not None
    desk.root.create_window(0, 0, 1, 1, 0, X.CopyFromParent).set_selection_owner(desk.dpy.intern_atom("CLIPBOARD"), X.CurrentTime)
    desk.dpy.sync()
    assert editor.program.wait(TIMEOUT) == 0


def test_large_pictures_go_in_pieces(desk):
    width, height = 1600, 1200
    noise = os.urandom(width * height * 3)  # nothing makes that smaller
    old = desk.tmp_path / "large.png"
    write_png(old, width, height, noise)
    program = shoot(desk, f"--edit={old}")
    wait_for(lambda: desk.prop(desk.root, "_NET_CLIENT_LIST"), "its window")
    desk.settled_pixels(0, 0, *SCREEN)
    desk.keys("Control_L", "c")
    wait_for(lambda: has_clipboard(desk), "the picture on the clipboard")

    dpy = desk.dpy
    window = desk.root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
    place, png = dpy.intern_atom("PLACE"), dpy.intern_atom("image/png")
    window.convert_selection(dpy.intern_atom("CLIPBOARD"), png, place, X.CurrentTime)

    event = wait_for(lambda: dpy.pending_events() and dpy.next_event(), "an answer")
    while event.type != X.SelectionNotify:
        event = wait_for(lambda: dpy.pending_events() and dpy.next_event(), "an answer")
    assert event.property == place
    first = window.get_full_property(place, X.AnyPropertyType)
    assert first.property_type == dpy.intern_atom("INCR")
    window.delete_property(place)
    dpy.sync()
    pieces = []
    while not pieces or pieces[-1]:
        wait_for(lambda: (p := window.get_full_property(place, X.AnyPropertyType)) is not None and pieces.append(bytes(p.value)) is None, "a piece")
        window.delete_property(place)
        dpy.sync()
    whole = b"".join(pieces)
    assert len(pieces) > 2 and len(whole) == first.value[0]
    copy = desk.tmp_path / "copy.png"
    copy.write_bytes(whole)
    _, _, colour = read_png(copy)
    assert colour(1599, 1199) == noise[-3:].hex() and program.poll() is None


@pytest.mark.parametrize("content", [None, b"", b"no picture"])
def test_unreadable_picture(desk, content):
    file = desk.tmp_path / "bad.png"
    if content is not None:
        file.write_bytes(content)
    done = subprocess.run([PROGRAM, f"--edit={file}"], env=desk.env, capture_output=True, text=True, timeout=TIMEOUT, check=False)
    assert done.returncode == 1 and str(file) in done.stderr


def test_another_picture(desk):
    """The window is not on the picture that it takes."""
    editor = Editor(desk)
    desk.keys("Control_L", "n")
    wait_for(lambda: not desk.prop(desk.root, "_NET_CLIENT_LIST"), "the window goes away")
    editor.find()
    width, height, colour = editor.copied()
    assert (width, height) == SCREEN
    assert {colour(x, y) for x in range(200, 1100, 50) for y in range(100, 700, 50)} == {"000000"}, "only the empty screen"
    assert read_png(editor.file)[:2] == editor.size, "the old file stays"


def test_pen_and_removing(desk):
    editor = Editor(desk)
    desk.type_key("2")
    desk.move(*editor.at(40, 40))
    desk.press_button(True)
    for x, y in ((80, 40), (80, 90), (120, 90)):
        desk.move(*editor.at(x, y))
        wait_for(lambda x=x, y=y: editor.colour(x - 1, y - 1) == RED, "the pen follows")
    desk.press_button(False)
    desk.settled_pixels(0, 0, *SCREEN)
    assert editor.colour(80, 65) == RED and editor.colour(60, 65) == GROUND
    desk.type_key("1")
    desk.click(*editor.at(80, 65))
    desk.type_key("Delete")
    wait_for(lambda: editor.colour(80, 65) == GROUND, "it is removed")

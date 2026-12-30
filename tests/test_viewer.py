# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
"""The program for looking at pictures."""

import os
import struct
import zlib

import pytest
from conftest import SCREEN, Desktop, wait_for

RED, GREEN, BLUE = (255, 0, 0), (0, 255, 0), (0, 0, 255)


def png(path, colours, width=200, height=100):
    """Columns of these colours, all as wide."""
    row = b"\0" + b"".join(bytes(colours[x * len(colours) // width]) for x in range(width))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(row * height)) + chunk(b"IEND", b""))


@pytest.fixture
def desk(tmp_path):
    d = Desktop(tmp_path, env={"XDG_DATA_HOME": str(tmp_path / "data"), "XDG_DATA_DIRS": str(tmp_path / "none"),
                               "NTK_RELIEF_THEME": "dark"})
    d.folder = tmp_path / "pictures"
    d.folder.mkdir()
    yield d
    d.close()


def start(d, *arguments):
    d.program = d.start([os.environ["NEXO_VIEWER"], *map(str, arguments)])
    window = wait_for(lambda: d.prop(d.root, "_NET_CLIENT_LIST"), "the window")[0]
    wait_for(lambda: d.active() == window, "it has the keyboard")
    d.window = d.dpy.create_resource_object("window", window)


def at(d, dx=0, dy=0):
    """The colour so far from the middle of the picture's place."""
    g, p = d.window.get_geometry(), d.window.translate_coords(d.root, 0, 0)
    bar = 0 if (g.width, g.height) == tuple(SCREEN) else 52
    return next(iter(d.pixels(-p.x + g.width // 2 + dx, -p.y + (g.height - bar) // 2 + dy, 1, 1)))


def test_goes_through_the_folder(desk):
    for name, colour in (("photo 10.png", BLUE), ("photo 2.png", GREEN), ("Photo 1.png", RED)):
        png(desk.folder / name, [colour])
    (desk.folder / "notes.txt").write_text("no picture", encoding="utf-8")
    start(desk, desk.folder / "Photo 1.png")
    for key, colour in ((None, "ff0000"), ("Right", "00ff00"), ("space", "0000ff"), ("Right", "ff0000"), ("Left", "0000ff")):
        if key:
            desk.type_key(key)
        wait_for(lambda: at(desk) == colour, f"{colour} after {key}")
    assert desk.window.get_wm_name() == "photo 10.png"


def test_only_the_given_ones(desk):
    for name, colour in (("a.png", RED), ("b.png", GREEN), ("c.png", BLUE)):
        png(desk.folder / name, [colour])
    start(desk, desk.folder / "a.png", desk.folder / "c.png")
    wait_for(lambda: at(desk) == "ff0000", "the first")
    desk.type_key("Right")
    wait_for(lambda: at(desk) == "0000ff", "the other one")
    desk.type_key("Right")
    wait_for(lambda: at(desk) == "ff0000", "the first again")


def test_turns_and_zooms(desk):
    png(desk.folder / "a.png", [RED, BLUE])
    start(desk, desk.folder / "a.png")
    wait_for(lambda: (at(desk, -90), at(desk, 90)) == ("ff0000", "0000ff"), "red on the left")
    desk.type_key("r")
    wait_for(lambda: (at(desk, 0, -90), at(desk, 0, 90)) == ("ff0000", "0000ff"), "red above")
    ground = at(desk, 90)
    desk.type_key("r", shift=True)
    wait_for(lambda: at(desk, 90) == "0000ff", "as before")
    assert at(desk, 150) == ground
    for _ in range(3):
        desk.type_key("equal")
    wait_for(lambda: at(desk, 150) == "0000ff", "larger")
    desk.type_key("0")
    wait_for(lambda: at(desk, 150) == ground, "all of it")
    before = (desk.folder / "a.png").read_bytes()
    assert before[:4] == b"\x89PNG", "turning doesn't write"


def test_full_screen_and_back(desk):
    png(desk.folder / "a.png", [RED])
    start(desk, desk.folder / "a.png")
    size = desk.window.get_geometry().width
    desk.type_key("f")
    wait_for(lambda: desk.window.get_geometry().width == SCREEN[0] and at(desk) == "ff0000", "the whole screen")
    assert desk.pixels(0, SCREEN[1] - 20, SCREEN[0], 1) == {"000000"}, "without the keys"
    desk.type_key("Escape")
    wait_for(lambda: desk.window.get_geometry().width == size, "a window again")
    desk.type_key("Escape")
    assert desk.program.wait(5) == 0


def test_delete_moves_to_the_trash(desk):
    png(desk.folder / "a.png", [RED])
    png(desk.folder / "b.png", [GREEN])
    start(desk, desk.folder / "a.png")
    wait_for(lambda: at(desk) == "ff0000", "the picture")
    desk.type_key("Delete")
    wait_for(lambda: at(desk) == "00ff00", "the next one")
    assert not (desk.folder / "a.png").exists()
    assert (desk.tmp_path / "data/Trash/files/a.png").exists()
    desk.type_key("Delete")
    wait_for(lambda: desk.window.get_wm_name() == "Pictures", "none left")


def test_broken_and_strange_files(desk):
    (desk.folder / "a.png").write_bytes(b"\x89PNG\r\n\x1a\nbroken")
    (desk.folder / "b.jpg").write_bytes(b"")
    (desk.folder / "c.svg").write_text("<svg", encoding="utf-8")
    png(desk.folder / "d.jpg", [GREEN])  # the name is wrong, the picture isn't
    os.mkfifo(desk.folder / "pipe.png")
    start(desk, desk.folder / "a.png")
    for _ in range(3):
        desk.type_key("Right")
    wait_for(lambda: at(desk) == "00ff00", "the good one after them")
    desk.type_key("Right")
    wait_for(lambda: desk.window.get_wm_name() == "a.png", "the pipe isn't one of them")
    assert desk.program.poll() is None

# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The program for looking at pictures."""

import base64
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


def test_ground_behind_the_picture(desk):
    """A picture in the colour of the theme can be told from it."""
    desk.start_settings()
    png(desk.folder / "a.png", [RED])
    start(desk, desk.folder / "a.png")
    wait_for(lambda: at(desk) == "ff0000", "the picture")
    for ground, colours in (("light", {"ffffff"}), ("dark", {"181818"}), ("checks", {"c8c8c8", "989898"})):
        desk.setting("ViewerGround", ("s", ground))
        wait_for(lambda: {at(desk, x, 100) for x in range(0, 48, 4)} == colours, ground)  # noqa: B023 - used at once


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
    wait_for(lambda: desk.window.get_wm_name() == "pictures", "none left, so the folder is shown")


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


# Made with ImageMagick: 200 x 100 points, blue, or red and green by turns.
SAMPLES = {
    "anim.gif": (
        "R0lGODlhyABkAPAAAP8AAAAAACH/C05FVFNDQVBFMi4wAwEAAAAh+QQAHgAAACwAAAAAyABkAAACroSPqcvtD6OctNqLs968+w+G4kiW5omm6s"
        "q27gvH8kzX9o3n+s73/g8MCofEovGITCqXzKbzCY1Kp9Sq9YrNarfcrvcLDovH5LL5jE6r1+y2+w2Py+f0uv2Oz+v3/L7/DxgoOEhYaHiImKi4"
        "yNjo+AgZKTlJWWl5iZmpucnZ6fkJGio6SlpqeoqaqrrK2ur6ChsrO0tba3uLm6u7y9vr+wscLDxMXGx8jJysvIxWAAAh+QQAHgAAACwAAAAAyA"
        "BkAIAA/wAAAAACroSPqcvtD6OctNqLs968+w+G4kiW5omm6sq27gvH8kzX9o3n+s73/g8MCofEovGITCqXzKbzCY1Kp9Sq9YrNarfcrvcLDovH"
        "5LL5jE6r1+y2+w2Py+f0uv2Oz+v3/L7/DxgoOEhYaHiImKi4yNjo+AgZKTlJWWl5iZmpucnZ6fkJGio6SlpqeoqaqrrK2ur6ChsrO0tba3uLm6"
        "u7y9vr+wscLDxMXGx8jJysvIxWAAA7"
    ),
    "anim.webp": (
        "UklGRpAAAABXRUJQVlA4WAoAAAACAAAAxwAAYwAAQU5JTQYAAAD/////AABBTk1GLgAAAAAAAAAAAMcAAGMAACwBAAJWUDhMFQAAAC/HwBgABx"
        "D9j/4HABTp/3+J6H8qHABBTk1GLgAAAAAAAAAAAMcAAGMAACwBAABWUDhMFQAAAC/HwBgAB9D/iP4HABTp/3+J6H8qHAA="
    ),
    "still.webp": (
        "UklGRiIAAABXRUJQVlA4TBUAAAAvx8AYAAcQ0f/+BwAU6f9/ieh/KhwA"
    ),
    "still.avif": (
        "AAAAHGZ0eXBhdmlmAAAAAG1pZjFhdmlmbWlhZgAAANZtZXRhAAAAAAAAACFoZGxyAAAAAAAAAABwaWN0AAAAAAAAAAAAAAAAAAAAACJpbG9jAA"
        "AAAERAAAEAAQAAAAAA+gABAAAAAAAAAD4AAAAjaWluZgAAAAAAAQAAABVpbmZlAgAAAAABAABhdjAxAAAAAA5waXRtAAAAAAABAAAAVmlwcnAA"
        "AAA4aXBjbwAAAAxhdjFDgUBsAAAAABRpc3BlAAAAAAAAAMgAAABkAAAAEHBpeGkAAAAAAwwMDAAAABZpcG1hAAAAAAAAAAEAAQOBAgMAAABGbW"
        "RhdBIACgpYHbHxtaAhoNwgMi4SUeHhiGJpppmgBUDPzAxgvf/qBBnzHFqQj/FutGrrzsS3RPJFvglss6i+9NWA"
    ),
    "still.tif": (
        "SUkqABQDAACAACBAB/v+BweEQmFQuGQ2HQ+IRGJROKRWLReMRmNRuOR2PR+QSGRSOSSWTSeUSmVSuWS2XS+YTGZTOOQWaTecTmdTueT2fT+gUG"
        "hUOiUWjUekUmPzalU2nU+oVGpVOqVWrVesVmtT6mVuvV+wWGxWOyWWzWe0WmO121W23W+4XG5XO6XW7VC2Xe9Xu+X2/X/AYHBUq84PDYfEYnFY"
        "vGY20YXHZHJZPKZXLZfMRDIZnOZ3PZ/QaHRVLN6PTafUanVavWQ3S63YbHZbPabW56/bbndbveb3fTvcb/hcPicXjceD8Hkcvmc3nc/LcrodPq"
        "dXrde09Lsdvud3vd+gdrwePyeXzeeM+L0ev2e33dz1e/5fP6fXdfH7fn9fv+Zj8P7AEAwFAa9P/AkDwRBMFK1A0FwdB8IQiriDQlCsLQvDCcwb"
        "DMOQ7D0PoTDcQRHEkSwVEUTRTFUVvnFEWRfGEYvhCkZRrG0bvLF0cR3HketjHUfSDIUhs5IEiSPJEksPI0lSbJ0nrlJkoSnKkqq/KUrSzLUtsJ"
        "GkuS/MEwqxLExTLM0zpPMk0TXNk2otNU3TjOU5oFOE6TvPExTtPM+T7Kk9z9QNBSJQFB0NQ8bULRFF0ZE1FUbSFIwxR9JUrS0Ty9S9NU3GVKU5"
        "T9QPfT1Q1JUrx1HU1U1U6tUVXV1XuPVtYVnWjd1lWtcVy1tb11XtfNDXlf2FYbK2DYlj2QxNjWTZlmr7ZdnWjaS42hadrWustq2xbduKzbVu3B"
        "cKn2/cVy3ModyXPdV1w1TN2XfeDH3deN6Xqr103tfN9I3fF939f6I37gGB4I5N54LhGEpngWFYbeuGYdiN2YhiWK3LimLYzbmMY1jtp45j2Q2Z"
        "kGRZLYeSZNlNdZRlWW1nlmXZjVWYZlmtQ5pm2c01nGdZ7SOeZ9oNEaBoWi0DomjaTPGkaVps46Zp2ozRqGparMOqatrMtaxrWuynrmvbDJWwbF"
        "ssh7Js20x5tG1bbGu2bduMWbhuW6xLum7bzD28b1vsL75v3AwhwHBcLAaAgAAQAAABAwABAAAAyAAAAAEBAwABAAAAZAAAAAIBAwADAAAA2gMA"
        "AAMBAwABAAAABQAAAAYBAwABAAAAAgAAAAoBAwABAAAAAQAAABEBBAABAAAACAAAABIBAwABAAAAAQAAABUBAwABAAAAAwAAABYBAwABAAAAZA"
        "AAABcBBAABAAAACwMAABwBAwABAAAAAQAAACkBAwACAAAAAAABAD0BAwABAAAAAgAAAD4BBQACAAAAEAQAAD8BBQAGAAAA4AMAAAAAAAAQABAA"
        "EACF61EAAACAAMP1qAAAAAACzcxMAAAAAAHNzEwAAACAAM3MTAAAAAACj8L1AAAAABA3GqAAAAAAAiuHCgAAACAA"
    ),
}


@pytest.mark.parametrize("name", SAMPLES)
def test_kinds_from_libraries(desk, name):
    (desk.folder / name).write_bytes(base64.b64decode(SAMPLES[name]))
    start(desk, desk.folder / name)
    if name.startswith("still"):
        wait_for(lambda: at(desk)[:3] == "000" and int(at(desk)[4:], 16) > 250, "blue")
        return
    for colour in ("ff0000", "00ff00", "ff0000"):
        wait_for(lambda: at(desk) == colour, f"{colour} in its turn")


def test_kinds_without_a_library(desk):
    (desk.folder / "a.ppm").write_bytes(b"P6\n# made by hand\n20 20\n255\n" + bytes(RED) * 400)
    (desk.folder / "b.pgm").write_text("P2 1 1 15 15", encoding="ascii")
    start(desk, desk.folder / "a.ppm")
    wait_for(lambda: at(desk) == "ff0000", "the PPM")
    desk.type_key("Right")
    wait_for(lambda: at(desk) == "ffffff", "the PGM")


LEFT, TOP, CELL = 224, 60, (188, 188)  # of the first one in the gallery, with the largest pictures


def cell(d, i):
    """The middle of the i-th picture in the gallery."""
    p, g = d.window.translate_coords(d.root, 0, 0), d.window.get_geometry()
    room = g.width - 12 - LEFT - 14 - 24
    wide = room // (room // CELL[0])
    return -p.x + LEFT + 12 + i % (room // CELL[0]) * wide + wide // 2, -p.y + TOP + 12 + i // (room // CELL[0]) * CELL[1] + 70


def colour(d, i):
    return next(iter(d.pixels(*cell(d, i), 1, 1)))


def rest(d):
    p, g = d.window.translate_coords(d.root, 0, 0), d.window.get_geometry()
    d.settled_pixels(-p.x, -p.y, g.width, g.height)


def title(d):
    return d.window.get_wm_name()


def test_browses_folders(desk):
    trip = desk.folder / "trip"
    trip.mkdir()
    png(trip / "b.png", [GREEN])
    png(trip / "a.png", [RED])
    png(desk.folder / "c.png", [BLUE])
    (desk.folder / "notes.txt").write_text("no picture", encoding="utf-8")
    start(desk, desk.folder)
    wait_for(lambda: colour(desk, 1) == "0000ff", "the picture after the folder")
    rest(desk)
    x, y = cell(desk, 0)
    desk.click(x, y)
    desk.click(x, y)
    wait_for(lambda: title(desk) == "trip", "in the other folder")
    wait_for(lambda: (colour(desk, 0), colour(desk, 1)) == ("ff0000", "00ff00"), "by their names")
    rest(desk)
    desk.type_key("b")
    desk.type_key("Return")
    wait_for(lambda: title(desk) == "b.png" and at(desk) == "00ff00", "the picture")
    desk.type_key("Right")
    wait_for(lambda: title(desk) == "a.png" and at(desk) == "ff0000", "the next one")
    desk.type_key("Escape")
    wait_for(lambda: title(desk) == "trip" and colour(desk, 1) == "00ff00", "back among them")
    rest(desk)
    desk.type_key("Return")
    wait_for(lambda: title(desk) == "a.png", "the last one is still selected")
    desk.type_key("g")
    wait_for(lambda: title(desk) == "trip", "back with the other key")
    rest(desk)
    desk.type_key("BackSpace")
    wait_for(lambda: title(desk) == "pictures", "the folder above")
    rest(desk)
    desk.type_key("Return")
    wait_for(lambda: title(desk) == "trip", "where it came from is selected")
    desk.type_key("Escape")
    desk.type_key("Escape")
    assert desk.program.wait(5) == 0


def test_starts_in_the_users_pictures(desk):
    mine = desk.tmp_path / "Mine"
    mine.mkdir()
    (desk.tmp_path / "user-dirs.dirs").write_text('XDG_PICTURES_DIR="$HOME/Mine"\n', encoding="utf-8")
    start(desk)
    wait_for(lambda: title(desk) == "Mine", "the folder")
    png(mine / "a.png", [RED])
    wait_for(lambda: colour(desk, 0) == "ff0000", "a new picture comes by itself")
    p = desk.window.translate_coords(desk.root, 0, 0)
    desk.click(-p.x + 100, -p.y + 63 + 35)  # Home, below Pictures
    wait_for(lambda: title(desk) == desk.tmp_path.name, "a place at the left")


def test_gallery_shows_all_kinds(desk):
    for name in ("anim.gif", "still.webp"):
        (desk.folder / name).write_bytes(base64.b64decode(SAMPLES[name]))
    (desk.folder / "v.ppm").write_bytes(b"P6\n200 100\n255\n" + bytes(GREEN) * 20000)
    (desk.folder / "x.png").write_bytes(b"broken")
    start(desk, desk.folder)
    wait_for(lambda: colour(desk, 0) == "ff0000" and int(colour(desk, 1)[4:], 16) > 250 and colour(desk, 2) == "00ff00", "GIF, WebP, PPM")
    assert desk.program.poll() is None


def test_only_the_selected_ones(desk):
    for name, colour_ in (("a.png", RED), ("b.png", GREEN), ("c.png", BLUE)):
        png(desk.folder / name, [colour_])
    start(desk, desk.folder)
    wait_for(lambda: colour(desk, 2) == "0000ff", "all of them")
    rest(desk)
    desk.type_key("a")
    desk.keys("Shift_L", "Right")
    desk.type_key("Return")
    wait_for(lambda: at(desk) == "ff0000", "the first")
    desk.type_key("Left")
    wait_for(lambda: at(desk) == "00ff00", "the second is the last")


def test_trash_and_rename_in_the_gallery(desk):
    png(desk.folder / "a.png", [RED])
    png(desk.folder / "b.png", [GREEN])
    start(desk, desk.folder)
    wait_for(lambda: colour(desk, 1) == "00ff00", "both")
    rest(desk)
    desk.type_key("a")
    desk.type_key("Delete")
    wait_for(lambda: colour(desk, 0) == "00ff00" and (desk.tmp_path / "data/Trash/files/a.png").exists(), "one left")
    rest(desk)
    desk.type_key("Home")
    desk.type_key("F2")
    rest(desk)
    desk.type("new")
    desk.type_key("Return")
    wait_for(lambda: [p.name for p in desk.folder.iterdir()] == ["new.png"], "another name")
    assert title(desk) == "pictures"


def test_asks_the_file_manager(desk):
    png(desk.folder / "a.png", [RED])
    start(desk, desk.tmp_path)
    rest(desk)
    desk.keys("Control_L", "o")
    wait_for(lambda: desk.active() not in (None, 0, desk.window.id), "the file manager")
    desk.settled_pixels(150, 60, 980, 670)
    desk.type(str(desk.folder / "a.png"))
    desk.type_key("Return")
    wait_for(lambda: title(desk) == "a.png" and at(desk) == "ff0000", "the picture")


def test_gallery_has_a_ground_of_its_own(desk):
    """Where cards and windows have other colours, all of the gallery is a card, and not only its corners."""
    desk.env.pop("NTK_RELIEF_THEME", None)
    desk.start_settings()
    desk.setting("Style", ("s", "cupertino"))
    desk.setting("Theme", ("s", "light"))
    png(desk.folder / "a.png", [BLUE])
    start(desk, desk.folder)
    wait_for(lambda: colour(desk, 0) == "0000ff", "the picture")
    rest(desk)
    x, y = cell(desk, 0)
    left = -desk.window.translate_coords(desk.root, 0, 0).x
    below, beside = desk.pixels(x, y + 3 * CELL[1] // 2, 1, 1), desk.pixels(left + 6, y, 1, 1)
    assert below == {"ffffff"} != beside, "white on the grey of the window"

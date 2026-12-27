# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
"""The wallpaper, the files on the desktop, and its menus."""

import os
import struct
import zlib

import pytest
from conftest import SCREEN, Desktop, wait_for
from test_taskbar import still_menus

RED, GREEN, BLUE = "ff0000", "00ff00", "0000ff"
FAR = SCREEN[0] - 1, SCREEN[1] - 1


def png(path, rows):
    """Rows of colours like "ff0000"."""
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data)))
    raw = b"".join(b"\0" + bytes.fromhex("".join(row)) for row in rows)
    path.write_bytes(b"\x89PNG\r\n\x1a\n"
                     + chunk(b"IHDR", struct.pack(">IIBBBBB", len(rows[0]), len(rows), 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
    return str(path)


def cell(i):
    """The middle of the picture of the i-th file."""
    return 12 + 52, 12 + i * 104 + 8 + 24


@pytest.fixture
def desk(tmp_path):
    share = tmp_path / "share"
    icons = share / "icons" / "Test"
    (icons / "apps").mkdir(parents=True)
    (icons / "index.theme").write_text(
        "[Icon Theme]\nName=Test\nDirectories=apps\n[apps]\nSize=48\nType=Scalable\n"
        "MinSize=8\nMaxSize=512\n", encoding="utf-8")
    for name, colour in (("folder", BLUE), ("text-plain", GREEN), ("mine", RED)):
        (icons / "apps" / f"{name}.svg").write_text(
            f'<svg xmlns="http://www.w3.org/2000/svg" width="48" height="48">'
            f'<rect width="48" height="48" fill="#{colour}"/></svg>', encoding="utf-8")
    (share / "applications").mkdir()
    for name, kind in (("edit", "text/plain"), ("files", "inode/directory")):
        (share / "applications" / f"{name}.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName={name}\nMimeType={kind};\n"
            f"Exec=sh -c \"echo {name} \\\"\\$1\\\" >> {tmp_path}/started\" x %f\n", encoding="utf-8")
    folder = tmp_path / "Pulpit"
    folder.mkdir()
    (tmp_path / "user-dirs.dirs").write_text('XDG_DESKTOP_DIR="$HOME/Pulpit"\n', encoding="utf-8")
    d = Desktop(tmp_path, env={"XDG_DATA_HOME": str(share), "XDG_DATA_DIRS": "/nonexistent",
                               "XDG_CONFIG_DIRS": "/nonexistent", "NTK_ICON_THEME": "Test",
                               "NTK_RELIEF_THEME": "dark"})
    d.folder = folder
    d.start_settings()
    yield d
    d.close()


def at(d, x, y):
    return next(iter(d.pixels(x, y, 1, 1)))


def started(d):
    file = d.tmp_path / "started"
    return file.read_text(encoding="utf-8").splitlines() if file.exists() else []


def test_is_below_everything(desk):
    window = desk.window()
    desk.start_desktop()
    g = window.get_geometry()
    place = desk.root.translate_coords(window, 0, 0)
    assert at(desk, place.x + g.width // 2, place.y + g.height // 2) == "336699"
    desk.click(*FAR)
    assert at(desk, place.x + g.width // 2, place.y + g.height // 2) == "336699", "not raised"


def test_picture_and_how_it_fits(desk):
    wide = png(desk.tmp_path / "wide ż.png", [[RED] * 40 + [GREEN] * 40 + [BLUE] * 40] * 30)
    assert desk.setting("Wallpaper", ("s", wide))
    desk.start_desktop()
    middle, side = (SCREEN[0] // 2, 200), (150, 200)
    wait_for(lambda: at(desk, *middle) == GREEN and at(desk, *side) == GREEN, "all filled")
    desk.setting("WallpaperFit", ("s", "stretch"))
    wait_for(lambda: at(desk, *side) == RED and at(desk, *FAR) == BLUE, "stretched")
    desk.setting("WallpaperFit", ("s", "center"))
    wait_for(lambda: at(desk, *side) not in (RED, GREEN, BLUE), "small")
    assert at(desk, SCREEN[0] // 2 - 50, SCREEN[1] // 2) == RED
    desk.setting("WallpaperFit", ("s", "tile"))
    wait_for(lambda: at(desk, 5, 5) == RED and at(desk, 125, 215) == RED, "tiles")
    desk.setting("Wallpaper", ("s", ""))
    wait_for(lambda: at(desk, 5, 5) != RED, "the pattern again")


def test_broken_pictures(desk):
    good = desk.tmp_path / "good.png"
    png(good, [[RED] * 8] * 8)
    half = desk.tmp_path / "half.png"
    half.write_bytes(good.read_bytes()[:50])
    text = desk.tmp_path / "text.jpg"
    text.write_text("no picture", encoding="utf-8")
    desk.start_desktop()
    for path in (half, text, desk.tmp_path / "none.png", desk.tmp_path):
        desk.setting("Wallpaper", ("s", str(path)))
        wait_for(lambda p=path: f"cannot read the picture {p}\n" in desk.output()
                 or at(desk, *FAR) not in (RED, "000000"), "the pattern")
    desk.setting("Wallpaper", ("s", str(good)))
    wait_for(lambda: at(desk, *FAR) == RED, "it goes on")


def test_files(desk):
    (desk.folder / "note.txt").write_text("x", encoding="utf-8")
    (desk.folder / "Folder").mkdir()
    entry = desk.folder / "run.desktop"
    entry.write_text("[Desktop Entry]\nType=Application\nName=Mine\nIcon=mine\n"
                     f"Exec=sh -c \"echo mine >> {desk.tmp_path}/started\"\n", encoding="utf-8")
    entry.chmod(0o755)
    desk.start_desktop()
    wait_for(lambda: [at(desk, *cell(i)) for i in range(3)] == [BLUE, RED, GREEN], "the files")
    for i in range(3):
        desk.click(*cell(i))
        assert len(started(desk)) == i, "one click only selects"
        desk.click(*cell(i))
        wait_for(lambda n=i: len(started(desk)) == n + 1, "opened")
    assert started(desk) == [f"files {desk.folder}/Folder", "mine", f"edit {desk.folder}/note.txt"]


def test_keys(desk):
    for name in ("a.txt", "b.txt", "c.txt"):
        (desk.folder / name).write_text("x", encoding="utf-8")
    desk.start_desktop()
    wait_for(lambda: at(desk, *cell(2)) == GREEN, "the files")
    desk.click(*cell(0))
    desk.type_key("Down")
    desk.type_key("Return")
    wait_for(lambda: started(desk) == [f"edit {desk.folder}/b.txt"], "the second one opened")
    desk.type_key("End")
    desk.type_key("Down")  # there is no other
    desk.type_key("Return")
    wait_for(lambda: started(desk)[1:] == [f"edit {desk.folder}/c.txt"], "the last one opened")


def test_untrusted_program(desk):
    entry = desk.folder / "invoice.desktop"
    entry.write_text("[Desktop Entry]\nType=Application\nName=invoice.pdf\nIcon=mine\n"
                     f"Exec=sh -c \"echo bad >> {desk.tmp_path}/started\"\n", encoding="utf-8")
    desk.start_desktop()
    wait_for(lambda: at(desk, *cell(0)) == GREEN, "a file like any other")
    desk.click(*cell(0))
    desk.click(*cell(0))
    wait_for(lambda: started(desk) == [f"edit {entry}"], "shown, not run")


def test_follows_the_folder(desk):
    desk.start_desktop()
    ground = at(desk, *cell(0))
    file = desk.folder / "new.txt"
    file.write_text("x", encoding="utf-8")
    wait_for(lambda: at(desk, *cell(0)) == GREEN, "the new file")
    desk.setting("DesktopIcons", ("b", False))
    wait_for(lambda: at(desk, *cell(0)) == ground, "no icons")
    desk.setting("DesktopIcons", ("b", True))
    wait_for(lambda: at(desk, *cell(0)) == GREEN, "icons")
    file.unlink()
    wait_for(lambda: at(desk, *cell(0)) == ground, "gone")
    desk.folder.rmdir()
    desk.folder.mkdir()
    file.write_text("x", encoding="utf-8")
    wait_for(lambda: at(desk, *cell(0)) == GREEN, "a new folder")


def test_hostile_files(desk):
    names = [b"\xff\xfe", b"@circle & %s %n", b"a" * 250, "ż".encode() * 120, b"line\nbreak", b" "]
    for name in names + [b"%04d" % i for i in range(300)]:
        with open(os.path.join(os.fsencode(desk.folder), name), "wb"):
            pass
    os.mkfifo(desk.folder / "0 pipe")  # reading it would wait for ever
    (desk.folder / "loop").symlink_to(desk.folder / "loop")
    desk.start_desktop()
    wait_for(lambda: at(desk, *cell(0)) == GREEN, "the files")
    x, y = cell(1)
    before = at(desk, x - 46, y)
    desk.click(x, y, number=3)
    wait_for(lambda: at(desk, x - 46, y) != before, "selected")
    desk.type_key("Escape")  # its menu
    desk.click(*cell(2))
    wait_for(lambda: at(desk, x - 46, y) == before, "another one selected")


def test_menu_and_style(desk):
    picture = png(desk.tmp_path / "red.png", [[RED]])
    desk.setting("Wallpaper", ("s", picture))
    desk.start_desktop()
    wait_for(lambda: at(desk, *FAR) == RED, "the picture")
    desk.click(600, 300, number=3)
    x, y, w, h = still_menus(desk, 1)[0]
    desk.click(x + 40, y + h - 14)  # pattern and colour
    x, y, w, h = still_menus(desk, 1)[0]
    assert (w, h) != (0, 0)
    desk.click(x + 16 + 112 + 50, y + 16 + 28 + 30)  # the second pattern
    wait_for(lambda: desk.setting("Wallpaper") == "", "the pattern in place of the picture")
    wait_for(lambda: at(desk, *FAR) != RED, "drawn")
    assert desk.setting("WallpaperPattern") == "waves"
    desk.click(20, SCREEN[1] - 20)
    wait_for(lambda: not still_menus(desk, 0), "closed")


def test_without_settings(tmp_path):
    d = Desktop(tmp_path, env={"XDG_DATA_DIRS": "/nonexistent"})
    d.start_desktop()
    d.close()

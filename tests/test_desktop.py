# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The wallpaper, the files on the desktop, and its menus."""

import os
import subprocess
import time

import pytest
from conftest import SCREEN, TIMEOUT, Desktop, png, wait_for
from system_services import BLOCKS, INSIDE, PASSPHRASE, STICK, VAULT, VAULT_OPEN, Disks
from test_taskbar import still_menus

RED, GREEN, BLUE = "ff0000", "00ff00", "0000ff"
DISK, CARD, HOME, EMPTY, FULL = "808080", "0080c0", "c08000", "408040", "804080"
NEXT_FROM_BELOW = 14 + 2 * 28  # its line in the menu: below are the fit, and patterns
FAR = SCREEN[0] - 1, SCREEN[1] - 1


# Cells are at least 104 pixels wide and high, and fill the screen.
STEP_X, STEP_Y = ((size - 24) // ((size - 24) // 104) for size in SCREEN)


def cell(i):
    """The middle of the picture of the i-th file."""
    return slot(0, i)


@pytest.fixture
def desk(tmp_path):
    share = tmp_path / "share"
    icons = share / "icons" / "Test"
    (icons / "apps").mkdir(parents=True)
    (icons / "index.theme").write_text(
        "[Icon Theme]\nName=Test\nDirectories=apps\n[apps]\nSize=48\nType=Scalable\n"
        "MinSize=8\nMaxSize=512\n", encoding="utf-8")
    for name, colour in (("folder", BLUE), ("text-plain", GREEN), ("mine", RED), ("drive-harddisk", DISK),
                         ("drive-removable-media", CARD), ("user-home", HOME), ("user-trash", EMPTY),
                         ("user-trash-full", FULL)):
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
    d.setting("DesktopDrives", ("b", False))  # or the file system would be before the files
    d.disks = None
    yield d
    if d.disks:
        d.disks.close()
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


def test_next_picture(desk):
    folder = desk.tmp_path / "pictures"
    folder.mkdir()
    for name, colour in (("a", RED), ("b", GREEN), ("c", BLUE)):
        png(folder / f"{name}.png", [[colour]])
    (folder / "d.txt").write_text("no picture", encoding="utf-8")
    desk.setting("WallpaperShuffled", ("b", False))
    desk.setting("Wallpaper", ("s", str(folder / "b.png")))
    desk.start_desktop()
    for name, colour in (("c", BLUE), ("a", RED)):
        desk.click(600, 300, number=3)
        x, y, w, h = still_menus(desk, 1)[0]
        desk.click(x + 40, y + h - NEXT_FROM_BELOW)
        wait_for(lambda n=name: desk.setting("Wallpaper") == str(folder / f"{n}.png"), "chosen")
        wait_for(lambda c=colour: at(desk, *FAR) == c, "the next one")


def test_pictures_of_single_monitors(desk):
    outputs = [line.split()[0] for line in subprocess.run(
        ["xrandr"], env=desk.env, check=True, capture_output=True, text=True, timeout=TIMEOUT).stdout.splitlines()
        if " connected" in line]
    red, green = (png(desk.tmp_path / f"{c}.png", [[c]]) for c in (RED, GREEN))
    desk.setting("Wallpaper", ("s", red))
    desk.setting("WallpaperOf", ("s", f"other={red};{outputs[0]}={green}"))
    desk.start_desktop()
    wait_for(lambda: at(desk, *FAR) == GREEN, "its own")
    desk.setting("WallpaperOf", ("s", ""))
    wait_for(lambda: at(desk, *FAR) == RED, "the one of all")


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
    pick(desk, *cell(0))
    desk.type_key("Down")
    desk.type_key("Return")
    wait_for(lambda: started(desk) == [f"edit {desk.folder}/b.txt"], "the second one opened")
    desk.type_key("End")
    desk.type_key("Down")  # there is no other
    desk.type_key("Return")
    wait_for(lambda: started(desk)[1:] == [f"edit {desk.folder}/c.txt"], "the last one opened")


def slot(column, row):
    """The middle of the picture in this cell."""
    return 12 + column * STEP_X + 52, 12 + row * STEP_Y + 32


def pick(d, *place):
    """Clicks a file, and waits for the desktop to have the keyboard."""
    d.click(*place)
    window = d.prop(d.root, "_NET_CLIENT_LIST")[0]
    wait_for(lambda: d.active() == window, "the desktop has the keyboard")


def drag(d, start, end):
    d.move(*start)
    time.sleep(0.03)
    d.press_button(True)
    for i in range(1, 5):
        d.move(*(a + (b - a) * i // 4 for a, b in zip(start, end, strict=True)))
        time.sleep(0.02)
    d.press_button(False)


def test_moved_icons_stay(desk):
    for name in ("a.txt", "b.txt"):
        (desk.folder / name).write_text("x", encoding="utf-8")
    desk.start_desktop()
    wait_for(lambda: at(desk, *slot(0, 1)) == GREEN, "the files")
    ground = at(desk, *slot(0, 2))
    drag(desk, slot(0, 0), slot(5, 3))
    wait_for(lambda: at(desk, *slot(5, 3)) == GREEN and at(desk, *slot(0, 0)) != GREEN, "moved")
    assert at(desk, *slot(0, 1)) == GREEN, "the other one stays"
    drag(desk, slot(0, 1), slot(5, 3))
    wait_for(lambda: at(desk, *slot(0, 1)) == GREEN, "they change places")
    (desk.folder / "c.txt").write_text("x", encoding="utf-8")
    wait_for(lambda: at(desk, *slot(0, 0)) == GREEN, "a new one takes a free place")
    desk.program.terminate()
    assert desk.program.wait(TIMEOUT) == 0
    wait_for(lambda: at(desk, *slot(5, 3)) == "000000", "gone")
    desk.start_desktop()
    wait_for(lambda: at(desk, *slot(5, 3)) == GREEN and at(desk, *slot(0, 1)) == GREEN, "as before")
    desk.click(*slot(5, 3))
    desk.click(*slot(5, 3))
    wait_for(lambda: started(desk) == [f"edit {desk.folder}/b.txt"], "b is where it was put")
    assert at(desk, *slot(0, 2)) == ground


def test_several_at_once(desk):
    """A frame around files chooses them; they are moved, opened and thrown away together."""
    for name in ("a.txt", "b.txt", "c.txt"):
        (desk.folder / name).write_text("x", encoding="utf-8")
    desk.start_desktop()
    wait_for(lambda: at(desk, *slot(0, 2)) == GREEN, "the files")
    right, below = 12 + STEP_X + 10, 12 + STEP_Y + 90
    drag(desk, (right, below), (20, 14))  # from an empty place, around the first two
    drag(desk, slot(0, 1), slot(4, 3))
    wait_for(lambda: at(desk, *slot(4, 2)) == GREEN and at(desk, *slot(4, 3)) == GREEN, "both moved")
    assert at(desk, *slot(0, 0)) != GREEN and at(desk, *slot(0, 1)) != GREEN
    assert at(desk, *slot(0, 2)) == GREEN, "the third stays"
    desk.click(*slot(4, 2), number=3)
    x, y, w, h = still_menus(desk, 1)[0]
    desk.click(x + 40, y + 16)
    wait_for(lambda: sorted(started(desk)) == [f"edit {desk.folder}/{n}.txt" for n in "ab"], "both opened")
    desk.type_key("Delete")
    wait_for(lambda: [p.name for p in desk.folder.iterdir()] == ["c.txt"], "both in the trash")
    desk.keys("Control_L", "a")
    desk.type_key("Delete")
    wait_for(lambda: not list(desk.folder.iterdir()), "all of them")


def test_trash_rename_and_new_folder(desk):
    (desk.folder / "a.txt").write_text("x", encoding="utf-8")
    desk.start_desktop()
    wait_for(lambda: at(desk, *slot(0, 0)) == GREEN, "the file")
    pick(desk, *slot(0, 0))
    desk.type_key("F2")
    desk.type("other")
    desk.type_key("Return")
    wait_for((desk.folder / "other.txt").exists, "the new name, with the old ending")
    assert not (desk.folder / "a.txt").exists()
    desk.type_key("F2")
    desk.type("no")
    desk.type_key("Escape")
    desk.type_key("Return")
    wait_for(lambda: started(desk) == [f"edit {desk.folder}/other.txt"], "the desktop has the keys again")
    pick(desk, *slot(0, 0))
    desk.type_key("Delete")
    wait_for((desk.tmp_path / "share/Trash/files/other.txt").exists, "in the trash")
    wait_for(lambda: at(desk, *slot(0, 0)) != GREEN, "not on the desktop")
    desk.click(600, 300, number=3)
    x, y, w, h = still_menus(desk, 1)[0]
    desk.click(x + 40, y + 32 + 16)  # the second line
    wait_for((desk.folder / "New folder").is_dir, "a new folder")
    wait_for(lambda: at(desk, *slot(0, 0)) == BLUE, "shown")
    desk.type("Music")
    desk.click(600, 300)
    wait_for((desk.folder / "Music").is_dir, "named at once")
    assert [f.name for f in desk.folder.iterdir()] == ["Music"]


def test_terminal(desk):
    """The one the user has chosen, and not just any."""
    for name in ("one", "two"):
        (desk.tmp_path / "share/applications" / f"{name}.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName={name}\nCategories=TerminalEmulator;\n"
            f"Exec=sh -c \"echo {name} \\$PWD >> {desk.tmp_path}/started\"\n", encoding="utf-8")
    (desk.tmp_path / "xdg-terminals.list").write_text("two.desktop\n", encoding="utf-8")
    desk.start_desktop()
    desk.click(600, 300, number=3)
    x, y, w, h = still_menus(desk, 1)[0]
    desk.click(x + 40, y + 2 * 32 + 16)  # the third line
    wait_for(lambda: started(desk) == [f"two {desk.folder}"], "in the folder of the desktop")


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


def show_disks(d, *names):
    """Starts the desktop with disks; those are mounted at folders of these names."""
    places = dict(zip((STICK, INSIDE, VAULT_OPEN), (d.tmp_path / name for name in names), strict=True))
    for place in places.values():
        place.mkdir()
    d.disks = Disks(d.env["DBUS_SYSTEM_BUS_ADDRESS"], places, more=True)
    d.setting("DesktopDrives", ("b", True))
    d.setting("Wallpaper", ("s", png(d.tmp_path / "plain.png", [["203040"]])))  # one can tell pale icons from it
    d.start_desktop()
    wait_for(lambda: at(d, *slot(0, 3)) != at(d, *slot(0, 5)), "the last one")
    return places


def pictures(d, count):
    return [at(d, *slot(0, row)) for row in range(count)]


def open_twice(d, *place):
    d.click(*FAR)
    pick(d, *place)
    d.click(*place)


def test_disks(desk):
    places = show_disks(desk, "stick", "music", "vault")
    file_system, inside, vault, stick, nothing = pictures(desk, 5)
    assert file_system == DISK, "the file system is always there"
    assert inside == vault not in (DISK, nothing), "pale, as it isn't mounted"
    assert stick not in (CARD, nothing)
    open_twice(desk, *slot(0, 0))
    wait_for(lambda: started(desk) == ["files /"], "the file system")
    open_twice(desk, *slot(0, 1))
    wait_for(lambda: started(desk)[1:] == [f"files {places[INSIDE]}"], "mounted and opened")
    assert [path for path, _ in desk.disks.called("Mount")] == [INSIDE]
    wait_for(lambda: at(desk, *slot(0, 1)) == DISK, "no longer pale")
    pick(desk, *slot(0, 1))
    for key in ("F2", "Delete"):  # it has neither a name to change nor a trash
        desk.type_key(key)
    desk.click(*slot(0, 1), number=3)
    x, y, w, h = still_menus(desk, 1)[0]
    desk.click(x + 40, y + h - 22 - 32)  # the last line but one
    desk.click(*FAR)
    wait_for(lambda: at(desk, *slot(0, 1)) == inside, "pale again")
    assert [path for path, _ in desk.disks.called("Unmount")] == [INSIDE]
    assert not desk.disks.called("Lock"), "that one isn't encrypted"


def test_information_about_a_disk(desk):
    show_disks(desk, "stick", "music", "vault")
    window = desk.active()
    for row in (0, 1):  # the file system, and a disk that isn't mounted
        desk.click(*slot(0, row), number=3)
        x, y, w, h = still_menus(desk, 1)[0]
        desk.click(x + 40, y + h - 22)  # the last line
        wait_for(lambda: desk.active() not in (window, None, 0), "a window about it")
        desk.settled_pixels(0, 0, *SCREEN)
        desk.type_key("Escape")
        wait_for(lambda: desk.active() in (window, None, 0), "closed")
    assert not desk.disks.called("Mount")


def test_stick_without_a_file_system(desk):
    """It is there, and says what is wrong. The whole stick isn't shown beside its part."""
    show_disks(desk, "stick", "music", "vault")
    before = pictures(desk, 6)
    drive = "/org/freedesktop/UDisks2/drives/Stick"
    whole = desk.disks.block("", drive=drive, files=False)
    whole["org.freedesktop.UDisks2.PartitionTable"] = {"Type": ("s", "dos")}
    desk.disks.add(BLOCKS + "sdw", whole)
    part = desk.disks.block("", drive=drive, files=False)
    part["org.freedesktop.UDisks2.Partition"] = {"IsContainer": ("b", False)}
    desk.disks.add(BLOCKS + "sdw1", part)
    wait_for(lambda: pictures(desk, 5)[4] != before[4], "one more")
    assert pictures(desk, 6)[5] == before[5], "and only one"
    window = desk.active()
    new = next(i for i in (3, 4) if pictures(desk, 5)[i])
    open_twice(desk, *slot(0, new))
    wait_for(lambda: desk.active() not in (window, None, 0), "a word about it")
    assert not desk.disks.called("Mount")


def test_encrypted_disk(desk):
    places = show_disks(desk, "stick", "music", "vault")
    window = desk.prop(desk.root, "_NET_CLIENT_LIST")[0]

    def answer(text):
        wait_for(lambda: desk.active() not in (window, None, 0), "the question")
        desk.settled_pixels(0, 0, *SCREEN)
        desk.type(text)
        desk.type_key("Return")

    open_twice(desk, *slot(0, 2))
    answer("wrong")
    wait_for(lambda: len(desk.disks.called("Unlock")) == 1, "a try")
    time.sleep(0.3)
    answer(PASSPHRASE)
    wait_for(lambda: started(desk) == [f"files {places[VAULT_OPEN]}"], "opened")
    assert [(path, body[0]) for path, body in desk.disks.called("Unlock")] == [(VAULT, "wrong"), (VAULT, PASSPHRASE)]
    wait_for(lambda: pictures(desk, 3)[2] == DISK, "at its place")
    desk.click(*slot(0, 2), number=3)
    x, y, w, h = still_menus(desk, 1)[0]
    desk.click(x + 40, y + h - 22 - 32)
    wait_for(lambda: desk.disks.called("Lock") == [(VAULT, ({},))], "locked again")
    wait_for(lambda: pictures(desk, 3)[2] != DISK, "pale")


def test_disks_change_during_the_question(desk):
    """The second question is asked while the answer to the first is handled: news from the bus then hung the desktop."""
    places = show_disks(desk, "stick", "music", "vault")
    window = desk.prop(desk.root, "_NET_CLIENT_LIST")[0]

    def question():
        wait_for(lambda: desk.active() not in (window, None, 0), "the question")
        desk.settled_pixels(0, 0, *SCREEN)

    open_twice(desk, *slot(0, 2))
    question()
    desk.type("wrong")
    desk.type_key("Return")
    wait_for(lambda: len(desk.disks.called("Unlock")) == 1, "a try")
    time.sleep(0.3)
    question()
    desk.disks.change(VAULT, "org.freedesktop.UDisks2.Block", IdLabel=("s", "Renamed"))
    time.sleep(0.3)
    desk.type(PASSPHRASE)
    desk.type_key("Return")
    wait_for(lambda: started(desk) == [f"files {places[VAULT_OPEN]}"], "opened")


def test_which_icons(desk):
    show_disks(desk, "stick", "music", "vault")
    (desk.folder / "note.txt").write_text("x", encoding="utf-8")
    wait_for(lambda: at(desk, *slot(0, 3)) == GREEN, "files are before sticks")
    ground = at(desk, *slot(0, 5))
    desk.setting("DesktopDrives", ("b", False))
    wait_for(lambda: at(desk, *slot(0, 0)) == GREEN, "no disks but the stick")
    desk.setting("DesktopRemovable", ("b", False))
    wait_for(lambda: at(desk, *slot(0, 1)) == ground, "no stick")
    desk.setting("DesktopHome", ("b", True))
    desk.setting("DesktopTrash", ("b", True))
    wait_for(lambda: pictures(desk, 3) == [HOME, EMPTY, GREEN], "home and trash")
    pick(desk, *slot(0, 2))
    desk.type_key("Delete")
    wait_for(lambda: pictures(desk, 3) == [HOME, FULL, ground], "something is in the trash")
    open_twice(desk, *slot(0, 0))
    wait_for(lambda: started(desk) == [f"files {desk.env['HOME']}"], "the home folder")
    (desk.tmp_path / "share/applications/org.nexodesktop.Files.desktop").write_text(
        "[Desktop Entry]\nType=Application\nName=ours\n"
        f"Exec=sh -c \"echo ours \\\"\\$1\\\" >> {desk.tmp_path}/started\" x\n", encoding="utf-8")
    open_twice(desk, *slot(0, 1))
    wait_for(lambda: started(desk)[1:] == ["ours trash:"], "our file manager shows the trash itself")
    desk.setting("DesktopIcons", ("b", False))
    assert pictures(desk, 2) == [HOME, FULL], "that is only about files"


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


def test_other_theme(desk):
    """The wallpaper follows the theme while everything runs."""
    desk.env.pop("NTK_RELIEF_THEME")
    desk.setting("Theme", ("s", "oled"))
    desk.start_desktop()

    def brightness():
        return sum(int(at(desk, SCREEN[0] - 5, 5)[i:i + 2], 16) for i in (0, 2, 4))
    wait_for(lambda: brightness() < 200, "a dark wallpaper")
    desk.setting("Theme", ("s", "light"))
    wait_for(lambda: brightness() > 500, "a light one")

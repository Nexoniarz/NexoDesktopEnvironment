# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The file manager, on a home of the test's own."""

import os
import struct
import subprocess
import sys
import time
import zlib
from pathlib import Path

import pytest
from Xlib import X
from Xlib.ext import xtest

sys.path.insert(0, os.environ["NDE_TESTS"])

from conftest import TIMEOUT, Desktop, wait_for  # noqa: E402
from system_services import STICK, Disks  # noqa: E402
from test_taskbar import still_menus  # noqa: E402

LEFT, TOP = 234, 60  # of the files, in the window
CELL, ROW, HEAD = 116, 34, 34
COLUMNS = 6
PLACE = 63 + 35  # the middle of Home, below Computer, on the left
RED = "ff0000"


@pytest.fixture
def desk(tmp_path):
    home = tmp_path / "home"
    (home / "docs").mkdir(parents=True)
    applications = tmp_path / "data" / "applications"
    applications.mkdir(parents=True)
    for name, kind in (("edit", "text/plain"), ("view", "text/plain")):
        (applications / f"{name}.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName=The program {name}\nMimeType={kind};\n"
            f"Exec=sh -c \"echo {name} \\\"\\$1\\\" >> {tmp_path}/started\" x %f\n", encoding="utf-8")
    (tmp_path / "mimeapps.list").write_text(
        "[Default Applications]\ntext/plain=edit.desktop\n", encoding="utf-8")
    fake = Path(__file__).with_name("bin")  # another gvfs than the computer's own
    d = Desktop(tmp_path, env={"PATH": f"{fake}:{os.environ['PATH']}", "HOME": str(home), "XDG_DATA_HOME": str(tmp_path / "data"),
                               "XDG_DATA_DIRS": str(tmp_path / "none"),
                               "XDG_CONFIG_DIRS": str(tmp_path / "none"), "NTK_RELIEF_THEME": "dark"})
    d.home, d.docs = home, home / "docs"
    d.trash = tmp_path / "data" / "Trash"
    d.service = None
    yield d
    d.close()
    if d.service:
        d.service.close()


def make(folder, *names):
    for name in names:
        (folder / name).write_text(name, encoding="utf-8")


def clients(d):
    return d.prop(d.root, "_NET_CLIENT_LIST") or []


def use_window(d, i):
    wait_for(lambda: d.active() == i, "it has the keyboard")
    d.window = d.dpy.create_resource_object("window", i)
    wait_for(lambda: title(d) not in ("", "Files"), "the folder is read")
    rest(d)


def start(d, *arguments, before=()):
    d.program = d.start([*before, os.environ["NEXO_FILES"], *map(str, arguments)])
    use_window(d, wait_for(lambda: clients(d), "the window")[0])


def corner(d):
    where = d.window.translate_coords(d.root, 0, 0)
    return -where.x, -where.y


def rest(d):
    d.settled_pixels(*corner(d), 980, 640)


def title(d):
    name = d.window.get_full_property(d.dpy.intern_atom("_NET_WM_NAME"), X.AnyPropertyType)
    return name.value.decode() if name else ""


def cell(i):
    """The middle of the picture of the i-th file, in the window."""
    return LEFT + 12 + i % COLUMNS * CELL + 58, TOP + 12 + i // COLUMNS * CELL + 36


def click(d, x, y, button=1):
    left, top = corner(d)
    d.click(left + x, top + y, button)


def pick(d, i):
    """Selects a file. The window manager sees a click first, so a key could overtake it."""
    click(d, *cell(i))
    rest(d)


def double_click(d, x, y):
    click(d, x, y)
    click(d, x, y)


def choose(d, number, count, menu=0):
    """Clicks on an entry of the last menu that is open."""
    x, y, w, h = still_menus(d, menu + 1)[menu]
    d.click(x + w // 2, y + int(h * (number + 0.5) / count))


def started(d):
    file = d.tmp_path / "started"
    return file.read_text(encoding="utf-8").splitlines() if file.exists() else []


def dialog(d, key):
    """Waits for a question and presses a key in it."""
    i = wait_for(lambda: next((i for i in clients(d) if d.active() == i != d.window.id), None), "the question")
    d.settled_pixels(200, 200, 880, 400)
    d.type_key(key)
    wait_for(lambda: i not in clients(d), "it is answered")


def names(folder):
    return sorted(p.name for p in folder.iterdir())


def test_goes_through_folders(desk):
    (desk.docs / "inner").mkdir()
    make(desk.docs, "a.txt")
    start(desk, desk.home)
    double_click(desk, *cell(0))
    wait_for(lambda: title(desk) == "docs", "the folder is open")
    rest(desk)
    desk.type_key("Return")  # nothing is selected yet
    double_click(desk, *cell(0))
    wait_for(lambda: title(desk) == "inner", "the next one")
    desk.type_key("BackSpace")
    wait_for(lambda: title(desk) == "docs", "up")
    rest(desk)
    desk.type_key("Return")  # where we came from is selected
    wait_for(lambda: title(desk) == "inner", "down again")
    desk.keys("Alt_L", "Left")
    wait_for(lambda: title(desk) == "docs", "back")
    desk.keys("Alt_L", "Left")
    wait_for(lambda: title(desk) == "inner", "further back")
    desk.keys("Alt_L", "Right")
    wait_for(lambda: title(desk) == "docs", "forward")
    click(desk, LEFT + 20, 12 + 18)
    wait_for(lambda: title(desk) == "inner", "the key for back")


def test_opens_files(desk):
    make(desk.docs, "a.txt", "b.txt", "c.txt")
    start(desk, desk.docs)
    double_click(desk, *cell(1))
    wait_for(lambda: started(desk) == [f"edit {desk.docs}/b.txt"], "the user's program")
    click(desk, *cell(2), 3)
    x, y, w, h = still_menus(desk, 1)[0]
    desk.move(x + w // 2, y + int(h * 1.5 / 8))
    choose(desk, 1, 4, menu=1)  # both programs, another one, and the default
    wait_for(lambda: started(desk)[-1] == f"view {desk.docs}/c.txt", "another program")


def test_change_the_default_program(desk):
    make(desk.docs, "a.txt")
    start(desk, desk.docs)
    click(desk, *cell(0), 3)
    x, y, w, h = still_menus(desk, 1)[0]
    desk.move(x + w // 2, y + int(h * 1.5 / 8))
    choose(desk, 3, 4, menu=1)
    wait_for(lambda: desk.active() not in (desk.window.id, 0), "the window with all programs")
    desk.settled_pixels(200, 100, 880, 600)
    desk.type("view")
    dialog(desk, "Return")
    assert started(desk) == [], "nothing is opened by that"
    assert "text/plain=view.desktop;" in (desk.tmp_path / "mimeapps.list").read_text(encoding="utf-8")
    double_click(desk, *cell(0))
    wait_for(lambda: started(desk) == [f"view {desk.docs}/a.txt"], "the new one")


def test_appimage(desk):
    """It is a program: after a question the first time it runs, and it can be put among the others."""
    runner = desk.tmp_path / "bin"  # a system may start them in its own way, so a real one wouldn't do
    runner.mkdir()
    (runner / "appimage-run").write_text(f'#!/bin/sh\necho "ran $1" >> {desk.tmp_path}/started\n', encoding="utf-8")
    (runner / "appimage-run").chmod(0o755)
    desk.env["PATH"] = f"{runner}:{desk.env['PATH']}"
    file = desk.docs / "Tool-1.2-x86_64.AppImage"
    file.write_bytes(b"\x7fELF\2\1\1\0AI\2" + bytes(100))
    start(desk, desk.docs)
    double_click(desk, *cell(0))
    dialog(desk, "Escape")
    assert started(desk) == [] and not os.access(file, os.X_OK)
    rest(desk)
    double_click(desk, *cell(0))
    dialog(desk, "Return")
    wait_for(lambda: started(desk) == [f"ran {file}"], "it runs")
    rest(desk)
    double_click(desk, *cell(0))
    wait_for(lambda: started(desk) == [f"ran {file}"] * 2, "without a question from now on")
    click(desk, *cell(0), 3)
    choose(desk, 1, 9)
    entry = desk.tmp_path / "data/applications" / f"appimage-{file.name}.desktop"
    wait_for(entry.exists, "its entry")
    text = entry.read_text(encoding="utf-8")
    assert "\nName=Tool\n" in text and f'"{file}"' in text
    rest(desk)
    click(desk, *cell(0), 3)
    choose(desk, 1, 9)
    wait_for(lambda: not entry.exists(), "it is gone again")


def test_file_as_argument(desk):
    make(desk.docs, "a.txt", "b c.txt")
    start(desk, f"file://{desk.docs}/b%20c.txt")
    assert title(desk) == "docs"
    desk.type_key("Return")
    wait_for(lambda: started(desk) == [f"edit {desk.docs}/b c.txt"], "it is selected")


def test_copy_cut_and_paste(desk):
    make(desk.docs, "a.txt", "b.txt")
    (desk.docs / "to").mkdir()
    start(desk, desk.docs)
    pick(desk, 1)
    desk.keys("Control_L", "c")
    double_click(desk, *cell(0))
    wait_for(lambda: title(desk) == "to", "the other folder")
    rest(desk)
    desk.keys("Control_L", "v")
    wait_for(lambda: names(desk.docs / "to") == ["a.txt"], "a copy")
    assert (desk.docs / "a.txt").exists()
    rest(desk)
    desk.keys("Control_L", "v")  # there is one already
    dialog(desk, "Escape")
    time.sleep(0.2)
    assert names(desk.docs / "to") == ["a.txt"]
    desk.type_key("BackSpace")
    wait_for(lambda: title(desk) == "docs", "up")
    rest(desk)
    pick(desk, 2)
    desk.keys("Control_L", "x")
    double_click(desk, *cell(0))
    wait_for(lambda: title(desk) == "to", "again")
    rest(desk)
    desk.keys("Control_L", "v")
    wait_for(lambda: names(desk.docs / "to") == ["a.txt", "b.txt"], "it has moved")
    assert not (desk.docs / "b.txt").exists()


def ask_selection(d, target):
    """What the clipboard has, as another program would get it."""
    w = d.root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
    clipboard, prop = d.dpy.intern_atom("CLIPBOARD"), d.dpy.intern_atom("TEST")
    w.convert_selection(clipboard, d.dpy.intern_atom(target), prop, X.CurrentTime)
    d.dpy.sync()
    end = time.monotonic() + TIMEOUT
    while time.monotonic() < end:
        while d.dpy.pending_events():
            event = d.dpy.next_event()
            if event.type == X.SelectionNotify:
                if event.property == X.NONE:
                    return None
                value = w.get_full_property(prop, X.AnyPropertyType).value
                return bytes(value) if not hasattr(value, "tolist") else value.tolist()
        time.sleep(0.01)
    raise AssertionError("no answer from the clipboard")


def test_clipboard_for_other_programs(desk):
    make(desk.docs, "a ż.txt", "b.txt")
    start(desk, desk.docs)
    desk.keys("Control_L", "a")
    desk.keys("Control_L", "x")
    first, second = f"file://{desk.docs}/a%20%C5%BC.txt", f"file://{desk.docs}/b.txt"
    wait_for(lambda: desk.dpy.get_selection_owner(desk.dpy.intern_atom("CLIPBOARD")) != X.NONE, "an owner")
    assert ask_selection(desk, "x-special/gnome-copied-files").decode() == f"cut\n{first}\n{second}"
    assert ask_selection(desk, "text/uri-list").decode() == f"{first}\r\n{second}\r\n"
    assert ask_selection(desk, "application/x-kde-cutselection") == b"1"
    assert ask_selection(desk, "UTF8_STRING").decode() == f"{desk.docs}/a ż.txt\n{desk.docs}/b.txt"
    assert ask_selection(desk, "image/png") is None


def offer(d, answers):
    """Another program that has files on the clipboard."""
    w = d.root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
    clipboard = d.dpy.intern_atom("CLIPBOARD")
    w.set_selection_owner(clipboard, X.CurrentTime)
    d.dpy.sync()

    def serve():
        from Xlib.protocol import event
        while d.dpy.pending_events():
            e = d.dpy.next_event()
            if e.type != X.SelectionRequest:
                continue
            data = answers.get(d.dpy.get_atom_name(e.target))
            if data is not None:
                e.requestor.change_property(e.property, e.target, 8, data)
            e.requestor.send_event(event.SelectionNotify(
                time=e.time, requestor=e.requestor, selection=e.selection, target=e.target,
                property=e.property if data is not None else X.NONE))
            d.dpy.flush()
    return serve


@pytest.mark.parametrize("kind", ["gnome", "kde", "nonsense"])
def test_paste_from_other_programs(desk, kind):
    make(desk.home, "x.txt")
    start(desk, desk.docs)
    address = f"file://{desk.home}/x.txt"
    serve = offer(desk, {
        "gnome": {"x-special/gnome-copied-files": f"copy\n{address}".encode()},
        "kde": {"text/uri-list": f"{address}\r\n".encode(), "application/x-kde-cutselection": b"1"},
        "nonsense": {"x-special/gnome-copied-files": b"cut\n\xff\xfehttp://x/", "text/uri-list": b"\0"}}[kind])
    desk.keys("Control_L", "v")

    def there():
        serve()
        return (desk.docs / "x.txt").exists()
    if kind == "nonsense":
        end = time.monotonic() + 0.5
        while time.monotonic() < end:
            assert not there()
        assert desk.program.poll() is None
    else:
        wait_for(there, "the file")
        wait_for(lambda: (desk.home / "x.txt").exists() == (kind == "gnome"), "only a cut one is gone")


def test_replace_keeps_the_old_one(desk):
    make(desk.home, "x.txt")
    (desk.docs / "x.txt").write_text("old", encoding="utf-8")
    start(desk, desk.home)
    pick(desk, 1)
    desk.keys("Control_L", "c")
    double_click(desk, *cell(0))
    wait_for(lambda: title(desk) == "docs", "the folder")
    rest(desk)
    desk.keys("Control_L", "v")
    wait_for(lambda: desk.active() != desk.window.id, "the question")
    desk.settled_pixels(200, 200, 880, 400)
    question = desk.dpy.create_resource_object("window", desk.active())
    where, size = question.translate_coords(desk.root, 0, 0), question.get_geometry()
    desk.click(-where.x + size.width - 275, -where.y + size.height - 45)  # the one at the left: replace
    wait_for(lambda: (desk.docs / "x.txt").read_text(encoding="utf-8") == "x.txt", "the new one")
    assert (desk.trash / "files" / "x.txt").read_text(encoding="utf-8") == "old"


def test_stop_copying(desk):
    big = desk.home / "big"
    with open(big, "wb") as file:
        file.truncate(3 * 2**30)  # takes no room, and long enough to be stopped
    start(desk, desk.home)
    pick(desk, 0)
    desk.type_key("Down")
    desk.type("b")
    desk.keys("Control_L", "c")
    double_click(desk, *cell(0))
    wait_for(lambda: title(desk) == "docs", "the folder")
    rest(desk)
    left, top = corner(desk)
    where = left + 980 - 12 - 45, top + 640 - 24 - 6 - 40 + 6 + 4
    before = desk.pixels(*where, 1, 20)
    desk.keys("Control_L", "v")
    wait_for(lambda: desk.pixels(*where, 1, 20) != before, "the key to stop it")
    assert names(desk.docs) == ["big"]
    desk.click(where[0], where[1] + 10)
    wait_for(lambda: names(desk.docs) == [], "no half of a file is left")
    assert big.stat().st_size == 3 * 2**30


def test_rename(desk):
    make(desk.docs, "a.txt", "b.txt")
    start(desk, desk.docs)
    pick(desk, 0)
    desk.type_key("F2")
    rest(desk)
    desk.type("new")
    desk.type_key("Return")
    wait_for(lambda: names(desk.docs) == ["b.txt", "new.txt"], "another name, the same ending")
    rest(desk)
    desk.type_key("F2")
    rest(desk)
    desk.type("b")
    desk.type_key("Return")
    dialog(desk, "Return")  # there is one already
    assert (desk.docs / "b.txt").read_text(encoding="utf-8") == "b.txt"
    assert (desk.docs / "new.txt").read_text(encoding="utf-8") == "a.txt"
    desk.type_key("F2")
    rest(desk)
    desk.type("x")
    desk.type_key("Escape")
    time.sleep(0.2)
    assert names(desk.docs) == ["b.txt", "new.txt"]


def test_new_folder(desk):
    start(desk, desk.docs)
    desk.keys("Control_L", "Shift_L", "n")
    wait_for(lambda: names(desk.docs) == ["New folder"], "a folder")
    rest(desk)
    desk.type("mine")
    desk.type_key("Return")
    wait_for(lambda: names(desk.docs) == ["mine"], "with the name one gives it")


def test_trash_and_back(desk):
    make(desk.docs, "a.txt", "b.txt")
    start(desk, desk.docs)
    pick(desk, 0)
    desk.type_key("Delete")
    wait_for(lambda: names(desk.docs) == ["b.txt"], "gone")
    wait_for(lambda: names(desk.trash / "files") == ["a.txt"], "in the trash")
    click(desk, 60, PLACE + 35)  # Trash is the second place here
    wait_for(lambda: title(desk) == "Trash", "the trash")
    rest(desk)
    click(desk, *cell(0), 3)
    choose(desk, 0, 3)
    wait_for(lambda: names(desk.docs) == ["a.txt", "b.txt"], "it is back")
    wait_for(lambda: names(desk.trash / "info") == [], "nothing is left of it")


def test_delete_asks(desk):
    make(desk.docs, "a.txt", "b.txt")
    start(desk, "trash:", )
    assert title(desk) == "Trash"
    desk.keys("Control_L", "l")
    rest(desk)
    desk.type_key("slash", shift=False)
    desk.type_key("Escape")
    desk.keys("Alt_L", "Home")
    wait_for(lambda: title(desk) == "home", "home")
    rest(desk)
    double_click(desk, *cell(0))
    wait_for(lambda: title(desk) == "docs", "docs")
    rest(desk)
    pick(desk, 0)
    desk.keys("Shift_L", "Delete")
    dialog(desk, "Escape")
    time.sleep(0.2)
    assert names(desk.docs) == ["a.txt", "b.txt"]
    desk.keys("Shift_L", "Delete")
    dialog(desk, "Return")
    wait_for(lambda: names(desk.docs) == ["b.txt"], "deleted")
    assert not desk.trash.exists()


def test_follows_the_folder(desk):
    start(desk, desk.docs)
    make(desk.docs, "a.txt")
    rest(desk)
    wait_for(lambda: opened(desk), "the new file is shown", timeout=8)
    (desk.docs / "a.txt").unlink()
    desk.docs.rmdir()
    wait_for(lambda: title(desk) == "home", "the folder is gone", timeout=8)


def opened(d):
    double_click(d, *cell(0))
    time.sleep(0.2)
    return started(d)


def test_selection(desk):
    make(desk.docs, *(f"{i}.txt" for i in range(1, 13)))
    start(desk, desk.docs)

    def selected():
        desk.keys("Control_L", "c")
        time.sleep(0.05)
        text = ask_selection(desk, "UTF8_STRING").decode()
        return [int(line.rsplit("/", 1)[1][:-4]) for line in text.split("\n")]
    pick(desk, 1)
    desk.keys("Shift_L", "Right")
    assert selected() == [2, 3]
    desk.keys("Shift_L", "Down")
    assert selected() == list(range(2, 10))
    code = desk.dpy.keysym_to_keycode(0xffe3)
    xtest.fake_input(desk.dpy, X.KeyPress, code)
    pick(desk, 4)
    xtest.fake_input(desk.dpy, X.KeyRelease, code)
    desk.dpy.sync()
    assert selected() == [2, 3, 4, 6, 7, 8, 9]
    desk.type("1")
    time.sleep(1)
    desk.type("1")
    desk.type("1")
    assert selected() == [11]
    # With a frame, from below the files up over the last two.
    left, top = corner(desk)
    desk.move(left + LEFT + 700, top + TOP + 300)
    desk.press_button(True)
    for x, y in ((650, 280), (560, 200), (490, 180)):
        desk.move(left + LEFT + x, top + TOP + y)
        time.sleep(0.03)
    desk.press_button(False)
    assert selected() == [11, 12]


def test_list_and_order(desk):
    (desk.docs / "a.txt").write_text("x" * 5000, encoding="utf-8")
    (desk.docs / "b.txt").write_text("x", encoding="utf-8")
    start(desk, desk.docs)
    desk.keys("Control_L", "2")
    rest(desk)
    double_click(desk, LEFT + 60, TOP + HEAD + ROW // 2)
    wait_for(lambda: started(desk) == [f"edit {desk.docs}/a.txt"], "by the name")
    click(desk, 980 - 12 - 14 - 12 - 150 - 45, TOP + 17)  # the size
    rest(desk)
    double_click(desk, LEFT + 60, TOP + HEAD + ROW // 2)
    wait_for(lambda: started(desk)[1:] == [f"edit {desk.docs}/b.txt"], "the smallest one first")
    options = (desk.tmp_path / "nexo" / "files.conf").read_text(encoding="utf-8")
    assert "layout=list" in options and "sort=size" in options


def test_filter_and_hidden(desk):
    make(desk.docs, "abc.txt", "Żółw.txt", ".zolty.txt")
    start(desk, desk.docs)
    desk.keys("Control_L", "f")
    desk.type("zol")
    rest(desk)
    double_click(desk, *cell(0))
    wait_for(lambda: started(desk) == [f"edit {desk.docs}/Żółw.txt"], "found without its accents")
    desk.keys("Control_L", "h")
    rest(desk)
    double_click(desk, *cell(0))
    wait_for(lambda: started(desk)[1:] == [f"edit {desk.docs}/.zolty.txt"], "a hidden one")
    desk.keys("Control_L", "f")
    desk.type_key("Delete")  # belongs to the text, not to the files
    desk.type_key("BackSpace")
    desk.keys("Control_L", "x")
    time.sleep(0.3)
    assert len(names(desk.docs)) == 3 and title(desk) == "docs"


def test_typed_path(desk):
    (desk.docs / "a b").mkdir()
    start(desk, desk.home)
    desk.keys("Control_L", "l")
    rest(desk)
    desk.type("docs")
    desk.type_key("slash")
    desk.type("a")
    desk.type_key("space")
    desk.type("b")
    desk.type_key("Return")
    wait_for(lambda: title(desk) == "a b", "it goes there")
    rest(desk)
    desk.keys("Control_L", "l")
    rest(desk)
    desk.type("missing")
    desk.type_key("Return")
    dialog(desk, "Return")
    assert title(desk) == "a b"


def test_drag_onto_a_folder(desk):
    (desk.docs / "to").mkdir()
    make(desk.docs, "a.txt", "b.txt")
    start(desk, desk.docs)
    left, top = corner(desk)

    def drag():
        x, y = cell(1)
        desk.move(left + x, top + y)
        desk.press_button(True)
        for part in range(1, 9):
            desk.move(left + x - part * CELL // 8, top + y)
            time.sleep(0.05)
        time.sleep(0.1)
        desk.press_button(False)
    drag()
    choose(desk, 1, 3)
    wait_for(lambda: names(desk.docs / "to") == ["a.txt"], "copied")
    assert (desk.docs / "a.txt").exists()
    rest(desk)
    (desk.docs / "to" / "a.txt").unlink()
    drag()
    choose(desk, 0, 3)
    wait_for(lambda: names(desk.docs) == ["b.txt", "to"], "moved")
    wait_for(lambda: names(desk.docs / "to") == ["a.txt"], "there")


def drag_to(d, i, x, y, lower=0):
    """From the i-th file to a place in the window."""
    left, top = corner(d)
    from_x, from_y = cell(i)
    from_y += lower
    steps = 10
    d.move(left + from_x, top + from_y)
    d.press_button(True)
    for part in range(1, steps + 1):
        d.move(left + from_x + (x - from_x) * part // steps, top + from_y + (y - from_y) * part // steps)
        time.sleep(0.05)
    time.sleep(0.1)
    d.press_button(False)


PATH_ROW = TOP - 30  # with the folders on the way
FOLDER_ABOVE = 447  # the key "docs" there, after "Home"
TAB_ROW = 34  # so much lower the files are with tabs above them


def test_drag_a_folder_to_places(desk):
    """Onto the path, the list at the left and the trash there."""
    inner = desk.docs / "inner"
    (inner / "moved").mkdir(parents=True)
    make(inner / "moved", "a.txt")
    start(desk, inner)
    drag_to(desk, 0, FOLDER_ABOVE, PATH_ROW)
    choose(desk, 0, 3)
    wait_for(lambda: names(desk.docs) == ["inner", "moved"], "one folder higher")
    assert names(desk.docs / "moved") == ["a.txt"] and not names(inner)
    desk.type_key("BackSpace")
    wait_for(lambda: title(desk) == "docs", "the folder above")
    rest(desk)
    drag_to(desk, 1, 100, PLACE)
    choose(desk, 1, 3)
    wait_for(lambda: names(desk.home) == ["docs", "moved"], "a copy at home")
    assert names(desk.home / "moved") == ["a.txt"] and (desk.docs / "moved").exists()
    rest(desk)
    drag_to(desk, 1, 100, PLACE + 35)
    wait_for(lambda: names(desk.docs) == ["inner"], "in the trash, without a question")
    assert names(desk.trash / "files") == ["moved"]


def test_drag_a_folder_to_a_tab(desk):
    for name in ("from", "to"):
        (desk.docs / name).mkdir()
    (desk.docs / "from" / "moved").mkdir()
    start(desk, desk.docs / "to")
    desk.keys("Control_L", "t")
    desk.keys("Control_L", "l")
    desk.type(str(desk.docs / "from"))
    desk.type_key("Return")
    wait_for(lambda: title(desk) == "from", "the other folder in a tab")
    rest(desk)
    drag_to(desk, 0, LEFT + 60, TOP + 14, lower=TAB_ROW)
    choose(desk, 0, 3)
    wait_for(lambda: names(desk.docs / "to") == ["moved"], "in the folder of the tab")
    assert not names(desk.docs / "from")


@pytest.mark.parametrize("keys, stays", [("x", False), ("c", True)], ids=["move", "copy"])
def test_send_a_folder_somewhere(desk, keys, stays):
    """It asks for the folder, and the change can be undone."""
    (desk.home / "goal").mkdir()
    (desk.docs / "sent").mkdir()
    make(desk.docs / "sent", "a.txt")
    desk.env["PATH"] = f"{Path(os.environ['NEXO_FILES']).parent}:{desk.env['PATH']}"
    start(desk, desk.docs)
    main = desk.window
    click(desk, *cell(0))
    desk.keys("Control_L", "Shift_L", keys)
    other = wait_for(lambda: next((i for i in clients(desk) if i != main.id), None), "the window that asks")
    use_window(desk, other)
    desk.keys("Control_L", "l")
    desk.type(str(desk.home / "goal"))
    desk.type_key("Return")
    rest(desk)
    assert not names(desk.home / "goal"), "that only goes there"
    desk.type_key("Return")  # this folder
    wait_for(lambda: names(desk.home / "goal") == ["sent"], "there")
    assert names(desk.home / "goal" / "sent") == ["a.txt"]
    assert (desk.docs / "sent").exists() is stays
    desk.window = main
    wait_for(lambda: desk.active() == main.id, "the first window again")
    desk.keys("Control_L", "z")
    wait_for(lambda: not names(desk.home / "goal"), "undone")
    assert names(desk.docs / "sent") == ["a.txt"]


def test_bookmark(desk):
    bookmarks = desk.tmp_path / "gtk-3.0" / "bookmarks"
    bookmarks.parent.mkdir()
    bookmarks.write_text("sftp://host/x Far\n", encoding="utf-8")
    start(desk, desk.docs)
    desk.keys("Control_L", "d")
    wait_for(lambda: bookmarks.read_text(encoding="utf-8") == f"sftp://host/x Far\nfile://{desk.docs}\n", "saved")
    desk.keys("Control_L", "d")
    wait_for(lambda: bookmarks.read_text(encoding="utf-8") == "sftp://host/x Far\n", "only ours is gone")


def test_pressed_bookmark_is_marked(desk):
    """And not the place that is the same folder."""
    bookmarks = desk.tmp_path / "gtk-3.0" / "bookmarks"
    bookmarks.parent.mkdir()
    bookmarks.write_text(f"file://{desk.home} Mine\n", encoding="utf-8")
    start(desk, desk.docs)
    first, own = PLACE, PLACE + 35 + 61

    def ground(y):
        left, top = corner(desk)
        return desk.pixels(left + 180, top + y, 1, 1)

    plain = ground(own)
    assert ground(first) == plain, "neither is open"
    for pressed, other in ((own, first), (first, own)):
        click(desk, 60, pressed)
        wait_for(lambda: title(desk) == "home", "it is open")
        desk.move(5, 5)
        rest(desk)
        assert ground(pressed) != plain and ground(other) == plain


def test_stick(desk):
    stick = desk.tmp_path / "stick"
    stick.mkdir()
    desk.service = Disks(desk.env["DBUS_SYSTEM_BUS_ADDRESS"], {STICK: stick})
    start(desk, desk.docs)
    # Places (home, trash), then the devices: the file system and the stick.
    click(desk, 60, PLACE + 2 * 35 + 26 + 35)
    wait_for(lambda: desk.service.called("Mount"), "it is mounted")
    wait_for(lambda: title(desk) == "stick", "and open")
    rest(desk)
    click(desk, 980 - 12 - 18, 12 + 18)
    x, y, w, h = still_menus(desk, 1)[0]
    desk.click(x + w // 2, y + h - 2 * 32 - 16)
    wait_for(lambda: desk.service.called("Unmount"), "it can be taken out")
    assert desk.service.called("Mount") == [(STICK, ({},))]


NETWORK = PLACE + 2 * 35 + 2 * 26 + 35  # below Home, Trash and the file system


def fill_form(d, *texts):
    """Waits for a form, goes through its fields and accepts it."""
    i = wait_for(lambda: next((i for i in clients(d) if d.active() == i != d.window.id), None), "the form")
    d.settled_pixels(200, 200, 880, 400)
    for number, text in enumerate(texts):
        if number:
            d.type_key("Tab")
        d.type(text)
    d.type_key("Return")
    wait_for(lambda: i not in clients(d), "it is filled")


def test_network_drive(desk):
    start(desk, desk.docs)
    click(desk, 60, NETWORK + 35)  # to add one
    fill_form(desk, "nas", "music")
    fill_form(desk, "x", "", "wrong")  # the user is there already: "me"
    i = wait_for(lambda: next((i for i in clients(desk) if desk.active() == i != desk.window.id), None), "again")
    desk.settled_pixels(200, 200, 880, 400)
    desk.type_key("Tab")  # from the password to the start again
    assert i in clients(desk)
    desk.type_key("Escape")
    wait_for(lambda: clients(desk) == [desk.window.id], "never mind")
    drives = desk.tmp_path / "nexo" / "network-drives.conf"
    assert drives.read_text(encoding="utf-8").splitlines()[1:] == ["smb://nas/music music (nas)"]
    rest(desk)
    click(desk, 60, NETWORK + 35)  # it is in the list now
    i = wait_for(lambda: next((i for i in clients(desk) if desk.active() == i != desk.window.id), None), "the login")
    desk.settled_pixels(200, 200, 880, 400)
    desk.type("right")
    desk.keys("Shift_L", "Tab")
    desk.keys("Shift_L", "Tab")
    desk.keys("Control_L", "a")
    desk.type("jan")
    desk.type_key("Return")
    wait_for(lambda: title(desk) == "music (nas)", "the drive is open")
    rest(desk)
    pick(desk, 0)
    desk.type_key("Return")
    wait_for(lambda: started(desk) and started(desk)[0].endswith("share=music/song.txt"), "a file on it")
    log = (desk.tmp_path / "gio.log").read_text(encoding="utf-8")
    assert "right" not in log and "right" not in drives.read_text(encoding="utf-8")
    click(desk, 60, NETWORK + 35, 3)
    choose(desk, 4, 6)
    wait_for(lambda: (desk.tmp_path / "unmounted").exists(), "disconnected")
    wait_for(lambda: title(desk) == "Computer", "we have left it")


def test_network_servers(desk):
    (desk.tmp_path / "gvfs" / "smb-share:server=nas,share=music").mkdir(parents=True)
    # Without this computer's network: what is there must not change the test.
    alone = ("unshare", "--user", "--map-root-user", "--net")
    if subprocess.run([*alone, "true"], check=False, capture_output=True, timeout=TIMEOUT).returncode != 0:
        pytest.skip("no namespaces for the network here")
    start(desk, desk.docs, before=alone)
    click(desk, 60, NETWORK)
    wait_for(lambda: title(desk) == "Network", "the network")
    rest(desk)
    double_click(desk, *cell(0))
    wait_for(lambda: title(desk) == "nas", "a server")
    rest(desk)
    pick(desk, 0)
    desk.type_key("Delete")  # nothing here can be deleted or renamed
    desk.type_key("F2")
    desk.keys("Control_L", "x")
    desk.type_key("Return")
    wait_for(lambda: title(desk) == "music (nas)", "a share")
    desk.keys("Alt_L", "Left")
    wait_for(lambda: title(desk) == "nas", "back")
    desk.keys("Control_L", "l")
    rest(desk)
    for key in "s f t p colon slash slash n o w h e r e".split():
        desk.type_key(key, shift=key == "colon")
    desk.type_key("Return")
    dialog(desk, "Return")  # there is no connection
    assert title(desk) == "nas"


def test_address_as_an_option(desk):
    (desk.tmp_path / "gvfs" / "smb-share:server=nas,share=music").mkdir(parents=True)
    start(desk, "smb://nas/music")
    wait_for(lambda: title(desk) == "music (nas)", "the drive")


def test_folder_in_the_list(desk):
    (desk.docs / "inner").mkdir()
    start(desk, desk.docs)
    click(desk, *cell(0), 3)
    x, y, w, h = still_menus(desk, 1)[0]
    # Open, in a new tab, in a window, a terminal, the list, cut, copy, move to, copy to, rename, trash, delete, properties
    desk.click(x + w // 2, y + int(h * 4.5 / 13))
    bookmarks = desk.tmp_path / "gtk-3.0" / "bookmarks"
    wait_for(lambda: bookmarks.exists() and "docs/inner" in bookmarks.read_text(encoding="utf-8"), "it is kept")
    rest(desk)
    click(desk, 60, PLACE + 35 + 61)
    wait_for(lambda: title(desk) == "inner", "from the list")
    rest(desk)
    click(desk, 60, PLACE + 35 + 61, 3)
    choose(desk, 4, 6)  # open, tab, window, terminal, out of the list, properties
    wait_for(lambda: bookmarks.read_text(encoding="utf-8") == "", "and out of it")


def test_terminal_the_user_has_chosen(desk):
    for name in ("one", "two"):
        (desk.tmp_path / "data" / "applications" / f"{name}.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName={name}\nCategories=TerminalEmulator;\n"
            f"Exec=sh -c \"echo {name} \\$PWD >> {desk.tmp_path}/started\"\n", encoding="utf-8")
    (desk.tmp_path / "xdg-terminals.list").write_text("two.desktop\n", encoding="utf-8")
    (desk.docs / "inner").mkdir()
    start(desk, desk.docs)
    click(desk, *cell(0), 3)
    choose(desk, 3, 13)
    wait_for(lambda: started(desk) == [f"two {desk.docs}/inner"], "in the folder")
    click(desk, LEFT + 300, TOP + 300, 3)
    x, y, w, h = still_menus(desk, 1)[0]
    desk.click(x + w // 2, y + h - 32 - 16)  # below are the properties
    wait_for(lambda: started(desk)[1:] == [f"two {desk.docs}"], "in this one")


def test_windows(desk):
    start(desk, desk.docs)
    first = desk.window.id
    desk.keys("Control_L", "n")
    second = wait_for(lambda: next((i for i in clients(desk) if i != first), None), "another window")
    use_window(desk, second)
    assert title(desk) == "docs"
    desk.keys("Control_L", "w")
    wait_for(lambda: clients(desk) == [first], "only the first one")
    use_window(desk, first)
    desk.keys("Control_L", "w")
    assert desk.program.wait(TIMEOUT) == 0


def options(d, **chosen):
    file = d.tmp_path / "nexo" / "files.conf"
    file.parent.mkdir(exist_ok=True)
    file.write_text("".join(f"{name.replace('_', '-')}={value}\n" for name, value in chosen.items()), encoding="utf-8")


def test_tabs(desk):
    (desk.docs / "inner").mkdir()
    start(desk, desk.docs)
    desk.keys("Control_L", "t")
    rest(desk)
    desk.keys("Alt_L", "Home")
    wait_for(lambda: title(desk) == "home", "the second tab goes elsewhere")
    rest(desk)
    desk.keys("Control_L", "Tab")
    wait_for(lambda: title(desk) == "docs", "the first one is as it was")
    rest(desk)
    x, y = cell(0)
    click(desk, x, y + 40, 2)  # below the row of tabs
    wait_for(lambda: title(desk) == "inner", "the middle button opens one more")
    rest(desk)
    desk.keys("Control_L", "w")
    wait_for(lambda: title(desk) == "home", "closed")
    rest(desk)
    desk.keys("Control_L", "Shift_L", "t")
    wait_for(lambda: title(desk) == "inner", "and open again")
    rest(desk)
    click(desk, LEFT + 60, TOP + 14)  # the first tab
    wait_for(lambda: title(desk) == "docs", "with the mouse")
    rest(desk)
    for left in (2, 1):
        desk.keys("Control_L", "w")
        rest(desk)
        assert len(clients(desk)) == 1, left
    desk.keys("Control_L", "w")
    assert desk.program.wait(TIMEOUT) == 0


def test_side_by_side(desk):
    (desk.docs / "to").mkdir()
    make(desk.docs, "a.txt")
    start(desk, desk.docs)
    pick(desk, 1)
    desk.keys("Control_L", "c")
    desk.type_key("F3")
    rest(desk)
    x, y = cell(0)
    double_click(desk, x + (980 - LEFT) // 2, y)  # the same folder at the right
    wait_for(lambda: title(desk) == "to", "only the right one goes there")
    rest(desk)
    desk.keys("Control_L", "v")
    wait_for(lambda: names(desk.docs / "to") == ["a.txt"], "a copy")
    rest(desk)
    desk.type_key("F6")
    rest(desk)
    desk.type_key("BackSpace")
    wait_for(lambda: title(desk) == "home", "the left one goes up")
    desk.type_key("F3")
    rest(desk)
    assert title(desk) == "home"


def test_undo(desk):
    make(desk.docs, "a.txt", "b.txt")
    start(desk, desk.docs)
    pick(desk, 0)
    desk.type_key("Delete")
    wait_for(lambda: names(desk.docs) == ["b.txt"], "in the trash")
    rest(desk)
    pick(desk, 0)
    desk.type_key("F2")
    rest(desk)
    desk.type("new")
    desk.type_key("Return")
    wait_for(lambda: names(desk.docs) == ["new.txt"], "another name")
    rest(desk)
    desk.keys("Control_L", "z")
    wait_for(lambda: names(desk.docs) == ["b.txt"], "its old name")
    rest(desk)
    desk.keys("Control_L", "z")
    wait_for(lambda: names(desk.docs) == ["a.txt", "b.txt"], "out of the trash")
    rest(desk)
    desk.keys("Control_L", "Shift_L", "z")
    wait_for(lambda: names(desk.docs) == ["b.txt"], "thrown away again")
    rest(desk)
    desk.keys("Control_L", "y")
    wait_for(lambda: names(desk.docs) == ["new.txt"], "and renamed again")
    rest(desk)
    desk.keys("Control_L", "y")  # there is nothing more
    time.sleep(0.2)
    assert names(desk.docs) == ["new.txt"]


def test_computer(desk):
    stick = desk.tmp_path / "stick"
    stick.mkdir()
    desk.service = Disks(desk.env["DBUS_SYSTEM_BUS_ADDRESS"], {STICK: stick})
    start(desk, "computer:")
    assert title(desk) == "Computer"
    rest(desk)
    pick(desk, 1)
    for key in ("Delete", "F2"):  # disks can't be deleted or renamed
        desk.type_key(key)
    desk.keys("Control_L", "x")
    desk.type_key("Return")
    wait_for(lambda: title(desk) == "stick", "it is mounted and open")
    rest(desk)
    click(desk, 60, PLACE - 35)
    wait_for(lambda: title(desk) == "Computer", "from the list at the left")
    rest(desk)
    click(desk, *cell(1), 3)
    choose(desk, 3, 5)  # open, tab, terminal, unmount, information
    wait_for(lambda: desk.service.called("Unmount"), "it can be taken out")
    assert stick.exists()


def test_a_disk_comes(desk):
    """Its line takes the place of others, of which nothing stays."""
    stick = desk.tmp_path / "stick"
    stick.mkdir()
    desk.service = Disks(desk.env["DBUS_SYSTEM_BUS_ADDRESS"], {STICK: stick})
    start(desk, desk.docs)
    rest(desk)
    x, y = corner(desk)
    first = PLACE + 2 * 35 + 26  # the file system, below the trash and a heading
    heading = first + 35 + 17 + 5, 16  # of the network, below the stick
    wait_for(lambda: len(desk.pixels(x + 38, y + first + 35 - 8, 20, 16)) > 1, "the stick")
    rest(desk)
    assert len(desk.pixels(x + 33, y + heading[0], 3, heading[1])) == 1, "no symbol before the heading"
    click(desk, 90, first, 3)
    choose(desk, 4, 5)  # open, tab, window, terminal, information
    wait_for(lambda: len(clients(desk)) == 2, "what is known about the file system")


def test_finds_in_folders_below(desk):
    (desk.docs / "one" / "two").mkdir(parents=True)
    make(desk.docs / "one" / "two", "deep.txt")
    make(desk.docs, "other.txt")
    start(desk, desk.docs)
    desk.keys("Control_L", "f")
    desk.type("deep")

    def found():
        double_click(desk, *cell(0))
        time.sleep(0.1)
        return started(desk)
    wait_for(found, "the file")
    assert started(desk)[0] == f"edit {desk.docs}/one/two/deep.txt"
    click(desk, *cell(0), 3)
    choose(desk, 1, 9)  # to its folder
    wait_for(lambda: title(desk) == "two", "where it is")


def test_preferences(desk):
    make(desk.docs, "a.txt")
    start(desk, desk.docs)
    desk.keys("Control_L", "comma")
    i = wait_for(lambda: next((i for i in clients(desk) if i != desk.window.id), None), "the window")
    window = desk.dpy.create_resource_object("window", i)
    wait_for(lambda: desk.active() == i, "it has the keyboard")

    def at():
        where = window.translate_coords(desk.root, 0, 0)
        return -where.x, -where.y
    desk.settled_pixels(*at(), 720, 620)
    left, top = at()
    file = desk.tmp_path / "nexo" / "files.conf"
    row = 20 + 34 + 10 + 10 + 32 + 2 * 44  # after a heading and two menus: each folder keeps its own view
    desk.click(left + 40, top + row + 17)
    wait_for(lambda: file.exists() and "own-looks=yes" in file.read_text(encoding="utf-8"), "it is saved")
    for page in range(1, 5):
        desk.click(left + 20 + int(680 * (page + 0.5) / 5), top + 37)
        desk.settled_pixels(left, top, 720, 620)
    desk.keys("Alt_L", "F4")
    wait_for(lambda: clients(desk) == [desk.window.id], "closed")
    use_window(desk, desk.window.id)
    desk.keys("Control_L", "2")
    looks = desk.tmp_path / "nexo" / "folder-looks.conf"
    wait_for(lambda: looks.exists() and looks.read_text(encoding="utf-8") == f"{desk.docs}=list name no 2\n", "of this folder only")
    assert "layout=icons" in file.read_text(encoding="utf-8")


def test_one_click_and_own_keys(desk):
    make(desk.docs, "a.txt", "b.txt")
    options(desk, single_click="yes", key_trash="Ctrl+E")
    start(desk, desk.docs)
    click(desk, *cell(1))
    wait_for(lambda: started(desk) == [f"edit {desk.docs}/b.txt"], "one click opens it")
    desk.type_key("Delete")  # does nothing now
    time.sleep(0.2)
    assert len(names(desk.docs)) == 2
    desk.keys("Control_L", "e")
    wait_for(lambda: names(desk.docs) == ["a.txt"], "the user's own key")


@pytest.mark.parametrize("choice", ["never", "ask", "run"])
def test_scripts(desk, choice):
    script = desk.docs / "do.txt"
    script.write_text(f"#!/bin/sh\necho \"ran in $PWD\" >> {desk.tmp_path}/started\n", encoding="utf-8")
    script.chmod(0o755)
    options(desk, scripts=choice)
    start(desk, desk.docs)
    double_click(desk, *cell(0))
    if choice == "ask":
        dialog(desk, "Escape")
        time.sleep(0.2)
        assert not started(desk)
        return
    wanted = f"ran in {desk.docs}" if choice == "run" else f"edit {script}"
    wait_for(lambda: started(desk) == [wanted], "only what the user wants")


@pytest.mark.parametrize("layout", ["icons", "list", "beside"])
def test_every_size(desk, layout):
    make(desk.docs, "a.txt", "b.txt")
    options(desk, layout=layout, dates="relative", side_symbols="no", side_icon=32, binary_sizes="no")
    start(desk, desk.docs)
    for key in ("minus", "0", "equal", "equal", "equal", "equal"):
        desk.keys("Control_L", key)
        rest(desk)
    desk.type_key("Home")
    desk.type_key("Right" if layout == "beside" else "Down" if layout == "list" else "Right")
    desk.type_key("Return")
    wait_for(lambda: started(desk) == [f"edit {desk.docs}/b.txt"], "the second one")
    desk.type_key("F9")
    rest(desk)
    assert desk.program.poll() is None


def test_tabs_of_the_last_time(desk):
    options(desk, keep_tabs="yes")
    start(desk, desk.docs)
    desk.keys("Control_L", "t")
    rest(desk)
    desk.keys("Alt_L", "Home")
    wait_for(lambda: title(desk) == "home", "another folder")
    desk.keys("Control_L", "q")
    assert desk.program.wait(TIMEOUT) == 0
    start(desk)
    wait_for(lambda: title(desk) == "home", "the tab one was in")
    rest(desk)
    desk.keys("Control_L", "Tab")
    wait_for(lambda: title(desk) == "docs", "and the other")


def ask_files(d, method, *addresses):
    subprocess.run(["dbus-send", "--session", "--print-reply", "--dest=org.freedesktop.FileManager1",
                    "/org/freedesktop/FileManager1", f"org.freedesktop.FileManager1.{method}",
                    "array:string:" + ",".join(addresses), "string:"],
                   env=d.env, check=True, capture_output=True, timeout=TIMEOUT)


def test_asked_by_other_programs(desk):
    make(desk.docs, "a.txt", "b.txt")
    start(desk, desk.home)
    first = desk.window.id
    ask_files(desk, "ShowItems", f"file://{desk.docs}/b.txt")
    use_window(desk, wait_for(lambda: next((i for i in clients(desk) if i != first), None), "a window"))
    assert title(desk) == "docs"
    desk.type_key("Return")
    wait_for(lambda: started(desk) == [f"edit {desk.docs}/b.txt"], "the file is selected")
    ask_files(desk, "ShowFolders", "file:///none", "http://x/", f"file://{desk.docs}")
    wait_for(lambda: len(clients(desk)) == 3, "one more")
    ask_files(desk, "ShowItemProperties", f"file://{desk.docs}/a.txt")
    wait_for(lambda: len(clients(desk)) == 4, "its properties")


def test_started_again(desk):
    options(desk, one_program="yes")
    start(desk, desk.docs)
    again = subprocess.run([os.environ["NEXO_FILES"], str(desk.home)], env=desk.env, timeout=TIMEOUT, check=False)
    assert again.returncode == 0
    wait_for(lambda: title(desk) == "home", "a tab in the same window")
    assert len(clients(desk)) == 1


def test_ends_with_an_open_menu(desk):
    """The end of the session doesn't wait for the user to leave a menu."""
    start(desk, desk.docs)
    click(desk, LEFT + 300, TOP + 300, 3)
    still_menus(desk, 1)
    desk.program.terminate()
    assert desk.program.wait(TIMEOUT) == 0


def use_properties(d):
    """Of the window that has just been opened; returns a function that waits until it is at rest."""
    i = wait_for(lambda: next((i for i in clients(d) if not d.window or i != d.window.id), None), "the window")
    wait_for(lambda: d.active() == i, "it has the keyboard")
    d.window = d.dpy.create_resource_object("window", i)

    def still():
        screen = d.root.get_geometry()
        d.settled_pixels(0, 0, screen.width, screen.height)
    still()
    return still


def test_properties(desk):
    """The access of a file: each kind of people has three boxes, and the file changes at once."""
    make(desk.docs, "run.txt")
    file = desk.docs / "run.txt"
    file.chmod(0o644)
    start(desk, desk.docs)
    pick(desk, 0)
    desk.keys("Alt_L", "Return")
    still = use_properties(desk)
    click(desk, desk.window.get_geometry().width * 5 // 6, 16 + 18)  # General, Details, Access
    still()
    rows, columns = 16 + 36 + 16 + 6 * 34 + 12 + 16 + 18, (16 + 150 + 12, 16 + 150 + 126 + 12)
    click(desk, columns[1], rows)
    wait_for(lambda: file.stat().st_mode & 0o777 == 0o444, "the owner may no longer change it")
    still()
    click(desk, columns[1], rows + 2 * 36)
    wait_for(lambda: file.stat().st_mode & 0o777 == 0o446, "but all others may")
    still()
    click(desk, columns[0] - 150, rows + 3 * 36 + 16)
    wait_for(lambda: file.stat().st_mode & 0o777 == 0o557, "those who may read it may run it")


def test_properties_of_folders(desk):
    """Of a place at the left, and of the folder one is in."""
    start(desk, desk.docs)
    for where, number, count in (((60, PLACE), 4, 5), ((LEFT + 300, TOP + 300), None, None)):
        click(desk, *where, 3)
        if number is None:
            x, y, w, h = still_menus(desk, 1)[0]
            desk.click(x + w // 2, y + h - 20)  # the last one
        else:
            choose(desk, number, count)  # open, tab, window, terminal, properties
        dialog(desk, "Escape")
        rest(desk)


def test_thumbnail(desk):
    rows = b"".join(b"\0" + bytes.fromhex(RED) * 300 for _ in range(300))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    (desk.tmp_path / "data" / "mime").mkdir()
    (desk.tmp_path / "data" / "mime" / "globs2").write_text("50:image/png:*.png\n", encoding="utf-8")
    header = struct.pack(">IIBBBBB", 300, 300, 8, 2, 0, 0, 0)
    (desk.docs / "a.png").write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                                      + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
    (desk.docs / "broken.png").write_bytes(b"\x89PNG\r\n\x1a\nnothing")
    huge = struct.pack(">IIBBBBB", 2**31 - 1, 2**31 - 1, 8, 6, 0, 0, 0)
    (desk.docs / "huge.png").write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", huge) + chunk(b"IEND", b""))
    start(desk, desk.docs)
    x, y = cell(0)
    left, top = corner(desk)
    wait_for(lambda: desk.pixels(left + x, top + y, 1, 1) == {RED}, "the picture")


def test_strange_names(desk):
    folder = os.fsencode(desk.docs)
    for name in (b"\xff\xfe.txt", b"new\nline", b"-rf", b"%n%s", b"x" * 255, b" "):
        with open(os.path.join(folder, name), "wb"):
            pass
    os.mkfifo(desk.docs / "pipe")
    os.symlink("loop", desk.docs / "loop")
    start(desk, desk.docs)
    desk.keys("Control_L", "a")
    desk.keys("Control_L", "2")
    rest(desk)
    desk.type_key("Delete")
    wait_for(lambda: names(desk.docs) == [], "all of them in the trash")
    assert len(os.listdir(desk.trash / "files")) == 8


def test_cannot_be_read(desk):
    if os.geteuid() == 0:
        pytest.skip("root may read everything")
    desk.docs.chmod(0)
    try:
        start(desk, desk.docs)
        assert title(desk) == "docs"
        desk.type_key("Return")
        desk.keys("Control_L", "a")
        rest(desk)
        assert desk.program.poll() is None
    finally:
        desk.docs.chmod(0o700)


def test_command_line(desk):
    run = subprocess.run([os.environ["NEXO_FILES"], "--version"], env=desk.env, capture_output=True,
                         text=True, timeout=TIMEOUT, check=False)
    assert run.returncode == 0 and run.stdout.startswith("nexo-files ")
    run = subprocess.run([os.environ["NEXO_FILES"], "--nonsense"], env=desk.env, capture_output=True,
                         text=True, timeout=TIMEOUT, check=False)
    assert run.returncode == 2 and "nonsense" in run.stderr


def choose_files(d, *options):
    """As another program asks for files (common/file_question.hpp); the answer comes on standard output."""
    d.program = subprocess.Popen([os.environ["NEXO_FILES"], *options], env=d.env, stdout=subprocess.PIPE, stderr=d.log, text=True)
    use_window(d, wait_for(lambda: clients(d), "the window")[0])


def answered(d):
    out, _ = d.program.communicate(timeout=TIMEOUT)
    return d.program.returncode, out.splitlines()


def test_choosing_a_typed_path(desk):
    make(desk.docs, "a.txt")
    choose_files(desk, "--choose=open", "--title=Which one", str(desk.home))
    assert title(desk) == "Which one"
    desk.type(f"{desk.docs}/a.txt")
    desk.type_key("Return")
    assert answered(desk) == (0, ["filter=0", f"file://{desk.docs}/a.txt"])


def test_choosing_another_filter(desk):
    make(desk.docs, "a.txt", "b.png")
    choose_files(desk, "--choose=open", "--filter=Texts\t*.txt", "--filter=Pictures\t*.png", str(desk.docs))
    click(desk, LEFT + 60, 640 - 26)
    rest(desk)
    desk.type_key("Down")
    desk.type_key("Return")
    rest(desk)
    double_click(desk, *cell(0))
    assert answered(desk) == (0, ["filter=1", f"file://{desk.docs}/b.png"])


def test_saving_takes_the_name_of_a_file(desk):
    make(desk.docs, "a.txt")
    choose_files(desk, "--choose=save", "--name=new.txt", str(desk.docs))
    pick(desk, 0)
    click(desk, 980 - 60, 640 - 26)
    dialog(desk, "Escape")  # keeps the old one
    rest(desk)
    desk.type("b")  # in place of what was before the ending
    desk.type_key("Return")
    assert answered(desk) == (0, ["filter=0", f"file://{desk.docs}/b.txt"])
    assert names(desk.docs) == ["a.txt"], "choosing doesn't write"


@pytest.mark.skipif(os.geteuid() == 0, reason="root can write everywhere")
def test_saving_where_one_cannot(desk):
    desk.docs.chmod(0o500)
    choose_files(desk, "--choose=save", "--name=new.txt", str(desk.docs))
    desk.type_key("Return")
    dialog(desk, "Return")
    desk.type_key("Escape")
    assert answered(desk) == (0, ["filter=0"])


def test_wrong_questions(desk):
    for wrong in (["--choose=all"], ["--title=x"], ["--choose=open", "--filter-at=x"]):
        assert subprocess.run([os.environ["NEXO_FILES"], *wrong], env=desk.env, capture_output=True, timeout=TIMEOUT).returncode == 2


def test_browses_pictures(desk):
    viewer = desk.tmp_path / "programs" / "nexo-viewer"
    viewer.parent.mkdir()
    viewer.write_text(f'#!/bin/sh\necho "$@" > {desk.tmp_path}/started\n', encoding="utf-8")
    viewer.chmod(0o755)
    desk.env["PATH"] = f"{viewer.parent}:{desk.env['PATH']}"
    start(desk, desk.home)
    click(desk, *cell(0), button=3)
    choose(desk, 3, 15)
    wait_for(lambda: started(desk) == [f"-- {desk.docs}"], "the viewer with the folder")

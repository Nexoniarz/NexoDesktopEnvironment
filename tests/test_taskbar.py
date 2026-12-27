# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
"""The taskbar as the user and other programs see it."""

import random
import subprocess
import time

import pytest
from conftest import SCREEN, Desktop, wait_for
from Xlib import X, Xatom

HEIGHT = 48
TOP = SCREEN[1] - HEIGHT
MIDDLE = TOP + HEIGHT // 2
START = (28, MIDDLE)
ICONS = {"one": "ff0000", "two": "00ff00", "three": "0000ff"}


def button(i):
    """The middle of the i-th program's button."""
    return 56 + i * 52 + 24, MIDDLE


@pytest.fixture
def bar(tmp_path):
    share = tmp_path / "share"
    applications = share / "applications"
    icons = share / "icons" / "Test"
    applications.mkdir(parents=True)
    (icons / "apps").mkdir(parents=True)
    (icons / "index.theme").write_text(
        "[Icon Theme]\nName=Test\nDirectories=apps\n[apps]\nSize=28\nType=Scalable\n"
        "MinSize=8\nMaxSize=512\n", encoding="utf-8")
    for name, colour in ICONS.items():
        (applications / f"{name}.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName={name.title()}\nIcon={name}\n"
            f"Exec=sh -c \"echo x >> {tmp_path}/started-{name}\"\nCategories=Office;\n",
            encoding="utf-8")
        (icons / "apps" / f"{name}.svg").write_text(
            f'<svg xmlns="http://www.w3.org/2000/svg" width="28" height="28">'
            f'<rect width="28" height="28" fill="#{colour}"/></svg>', encoding="utf-8")
    (tmp_path / "nexo").mkdir(exist_ok=True)
    (tmp_path / "nexo" / "taskbar.conf").write_text("pinned=one.desktop\npinned=two.desktop\n",
                                                   encoding="utf-8")
    d = Desktop(tmp_path, env={"XDG_DATA_HOME": str(share), "XDG_DATA_DIRS": "/nonexistent",
                               "XDG_CONFIG_DIRS": "/nonexistent", "XDG_CURRENT_DESKTOP": "NDE",
                               "NTK_ICON_THEME": "Test", "NTK_RELIEF_THEME": "dark"})
    d.start_taskbar()
    wait_for(lambda: icon_at(d, 0) == "ff0000", "the taskbar drawn")
    yield d
    d.close()


def icon_at(d, i):
    x, y = button(i)
    return next(iter(d.pixels(x, y - 4, 1, 1)))


def started(d, name):
    file = d.tmp_path / f"started-{name}"
    return file.read_text(encoding="utf-8").count("x") if file.exists() else 0


def menus(d):
    """Open menus: windows the window manager has put no frame around."""
    found = []
    for w in d.root.query_tree().children:
        attributes = w.get_attributes()
        if (attributes.override_redirect and attributes.map_state == X.IsViewable
                and attributes.win_class == X.InputOutput and not w.query_tree().children):
            g = w.get_geometry()
            if g.height > 25 and g.width > 60:
                found.append((g.x, g.y, g.width, g.height))
    return found


def still_menus(d, count):
    """Waits for that many menus that no longer move."""
    last = [None, 0]

    def still():
        now = menus(d)
        if now != last[0]:
            last[:] = [now, time.monotonic()]
        return len(now) == count and time.monotonic() - last[1] > 0.12
    wait_for(still, f"{count} menus at rest")
    return last[0]


def choose(d, number, count):
    """Clicks on an entry of the menu that is open."""
    x, y, w, h = still_menus(d, 1)[0]
    d.click(x + w // 2, y + int(h * (number + 0.5) / count))


def is_hidden(d, w):
    return d.dpy.intern_atom("_NET_WM_STATE_HIDDEN") in (d.prop(w, "_NET_WM_STATE") or [])


def test_place_at_the_bottom(bar):
    assert bar.prop(bar.root, "_NET_WORKAREA")[:4] == [0, 0, SCREEN[0], TOP]
    work = bar.window()
    assert bar.active() == work.id
    assert [icon_at(bar, i) for i in (0, 1)] == ["ff0000", "00ff00"], "icons of the theme"


def test_click_starts_a_pinned_program(bar):
    bar.click(*button(1))
    wait_for(lambda: started(bar, "two") == 1, "the program")
    assert started(bar, "one") == 0


def test_click_minimizes_and_brings_back(bar):
    w = bar.window("one")
    time.sleep(0.1)
    bar.click(*button(0))
    wait_for(lambda: is_hidden(bar, w), "minimized")
    bar.click(*button(0))
    wait_for(lambda: bar.active() == w.id, "back")
    bar.window("two")
    bar.click(*button(0))
    wait_for(lambda: bar.active() == w.id, "in front")
    assert started(bar, "one") == 0
    bar.click(*button(0), number=2)
    wait_for(lambda: started(bar, "one") == 1, "another one by the middle key")


def test_running_programs_get_a_button_while_they_run(bar):
    w = bar.window("three")
    wait_for(lambda: icon_at(bar, 2) == "0000ff", "a button")
    w.destroy()
    bar.dpy.sync()
    wait_for(lambda: icon_at(bar, 2) != "0000ff", "no button")


def test_unknown_program_shows_its_own_icon(bar):
    w = bar.root.create_window(0, 0, 300, 200, 0, X.CopyFromParent)
    w.set_wm_class("mystery", "Mystery")
    w.change_property(bar.dpy.intern_atom("_NET_WM_ICON"), Xatom.CARDINAL, 32,
                      [16, 16, *[0xFFFF00FF] * 256])
    w.map()
    wait_for(lambda: icon_at(bar, 2) == "ff00ff", "the window's icon")


def test_windows_of_one_program_share_a_button(bar):
    first = bar.window("first", "One")
    second = bar.window("second", "One")
    assert bar.active() == second.id
    time.sleep(0.1)
    bar.click(*button(0))
    choose(bar, 0, 2)
    wait_for(lambda: bar.active() == first.id, "the first window")


def test_skip_taskbar(bar):
    w = bar.root.create_window(0, 0, 300, 200, 0, X.CopyFromParent)
    w.set_wm_class("three", "three")
    w.change_property(bar.dpy.intern_atom("_NET_WM_STATE"), Xatom.ATOM, 32,
                      [bar.dpy.intern_atom("_NET_WM_STATE_SKIP_TASKBAR")])
    w.map()
    wait_for(lambda: bar.active() == w.id, "the window")
    time.sleep(0.2)
    assert icon_at(bar, 2) != "0000ff"


def test_unpin_is_remembered(bar):
    bar.click(*button(0), number=3)
    choose(bar, 1, 2)
    wait_for(lambda: icon_at(bar, 0) == "00ff00", "the other one in its place")
    assert "one.desktop" not in (bar.tmp_path / "nexo/taskbar.conf").read_text(encoding="utf-8")


def test_close_from_the_menu(bar):
    w = bar.window("one")
    w.change_property(bar.dpy.intern_atom("WM_PROTOCOLS"), Xatom.ATOM, 32,
                      [bar.dpy.intern_atom("WM_DELETE_WINDOW")])
    bar.dpy.sync()
    time.sleep(0.1)
    bar.click(*button(0), number=3)
    choose(bar, 2, 3)

    def asked():
        while bar.dpy.pending_events():
            event = bar.dpy.next_event()
            if event.type == X.ClientMessage and event.window == w:
                return event.data[1][0] == bar.dpy.intern_atom("WM_DELETE_WINDOW")
        return False
    wait_for(asked, "the request to close")


def test_start_menu_starts_programs(bar):
    bar.click(*START)
    first = still_menus(bar, 1)[0]
    assert first[1] + first[3] <= TOP, "it has to open above the bar"
    bar.move(first[0] + 30, first[1] + first[3] // 2)
    x, y, w, h = next(m for m in still_menus(bar, 2) if m[0] != first[0])
    bar.click(x + w // 2, y + h // 2)  # One, Three, Two
    wait_for(lambda: started(bar, "three") == 1, "the program")


def test_ends_with_a_menu_open(bar):
    bar.click(*START)
    wait_for(lambda: menus(bar), "the menu")
    bar.program.terminate()
    assert bar.program.wait(5) == 0


def test_show_desktop(bar):
    w = bar.window("one")
    bar.click(SCREEN[0] - 8, MIDDLE)
    wait_for(lambda: bar.prop(bar.root, "_NET_SHOWING_DESKTOP") == [1], "the desktop")
    bar.click(SCREEN[0] - 8, MIDDLE)
    wait_for(lambda: bar.prop(bar.root, "_NET_SHOWING_DESKTOP") == [0], "the windows")
    assert w.get_attributes()


def test_many_windows_and_hostile_properties(bar):
    rng = random.Random(8)
    atom = bar.dpy.intern_atom
    for i in range(60):
        w = bar.root.create_window(0, 0, 100, 100, 0, X.CopyFromParent)
        w.set_wm_class(f"w{i}", f"@w&{i}" + "x" * rng.choice([0, 5000]))
        w.set_wm_name("%s\n@&" * rng.choice([0, 1, 2000]))
        icon = [rng.choice([0, 1, 4, 65536, 2**32 - 1]) for _ in range(rng.randrange(40))]
        w.change_property(atom("_NET_WM_ICON"), Xatom.CARDINAL, 32, icon)
        w.change_property(atom("_NET_WM_STATE"), Xatom.STRING, 8, b"nonsense")
        w.map()
        if i % 3 == 0:
            w.destroy()
    bar.dpy.sync()
    wait_for(lambda: len(bar.prop(bar.root, "_NET_CLIENT_LIST") or []) >= 40, "the windows", 10)
    time.sleep(0.5)
    assert bar.program.poll() is None, bar.output()
    x = 56 + 24 // 2
    bar.click(x, MIDDLE)
    wait_for(lambda: started(bar, "one") == 1, "a narrow button that works")


def test_other_resolution(bar):
    def xrandr(*arguments):
        return subprocess.run(["xrandr", *arguments], env=bar.env, capture_output=True, text=True,
                              check=False, timeout=5)
    mode = "64 1024 1048 1184 1344 768 771 777 806".split()
    if xrandr("--newmode", "small", *mode).returncode:
        pytest.skip("Xvfb of the X.Org Server knows no other modes")
    for arguments in (("--addmode", "screen", "small"), ("--output", "screen", "--mode", "small")):
        result = xrandr(*arguments)
        assert result.returncode == 0, result.stderr
    wait_for(lambda: bar.prop(bar.root, "_NET_WORKAREA")[:4] == [0, 0, 1024, 768 - HEIGHT],
             "the taskbar at its new place")


def test_first_start_pins_the_users_programs(tmp_path):
    applications = tmp_path / "share" / "applications"
    applications.mkdir(parents=True)
    for name, more in (("files", ""), ("web", ""), ("term", "Categories=TerminalEmulator;\n")):
        (applications / f"{name}.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName={name}\nExec=true\n{more}", encoding="utf-8")
    (tmp_path / "mimeapps.list").write_text(
        "[Default Applications]\ninode/directory=files.desktop\n"
        "x-scheme-handler/https=web.desktop\n", encoding="utf-8")
    d = Desktop(tmp_path, env={"XDG_DATA_HOME": str(tmp_path / "share"),
                               "XDG_DATA_DIRS": "/nonexistent",
                               "XDG_CONFIG_DIRS": "/nonexistent"})
    try:
        d.start_taskbar()
        lines = (tmp_path / "nexo/taskbar.conf").read_text(encoding="utf-8").splitlines()
        assert lines[1:] == [f"pinned={n}.desktop" for n in ("files", "web", "term")]
    finally:
        d.close()

# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The taskbar as the user and other programs see it."""

import os
import random
import subprocess
import time
from pathlib import Path

import pytest
from conftest import SCREEN, Desktop, png, wait_for
from tray_programs import BusItem, FakeLogin, embed, pixmap
from Xlib import X, Xatom, error
from Xlib.ext import xtest
from Xlib.protocol import event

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
            f"Exec=sh -c \"echo x >> {tmp_path}/started-{name}\"\nCategories=Office;\n"
            + (f"Actions=more;\n[Desktop Action more]\nName=More\n"
               f"Exec=sh -c \"echo x >> {tmp_path}/started-more\"\n" if name == "three" else ""),
            encoding="utf-8")
        (icons / "apps" / f"{name}.svg").write_text(
            f'<svg xmlns="http://www.w3.org/2000/svg" width="28" height="28">'
            f'<rect width="28" height="28" fill="#{colour}"/></svg>', encoding="utf-8")
    (tmp_path / "nexo").mkdir(exist_ok=True)
    (tmp_path / "nexo" / "taskbar.conf").write_text("pinned=one.desktop\npinned=two.desktop\n",
                                                   encoding="utf-8")
    (tmp_path / "nexo" / "start.conf").write_text(
        "pattern=plain\ndesktop-offered=yes\ntile=one.desktop wide\ntile=gone.desktop\ntile=two.desktop\n", encoding="utf-8")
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
        try:
            attributes = w.get_attributes()
            if not (attributes.override_redirect and attributes.map_state == X.IsViewable
                    and attributes.win_class == X.InputOutput and not w.query_tree().children):
                continue
            g = w.get_geometry()
        except error.XError:
            continue  # it has just closed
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
    x, y, w, h = still_menus(bar, 1)[0]
    bar.click(x + w // 4, y + h // 2)
    wait_for(lambda: bar.active() == first.id, "the first window")
    wait_for(lambda: not menus(bar), "the pictures are gone")


def test_previews_of_windows(bar):
    """They come when the pointer rests on a button. The cross closes a window."""
    bar.start([os.environ["NEXO_COMPOSITOR"]])
    windows = [bar.window(name, "One") for name in ("first", "second")]
    windows[0].change_attributes(background_pixel=0xFF0000)
    windows[0].configure(stack_mode=X.Above)
    windows[0].clear_area()
    protocols, delete = (bar.dpy.intern_atom(name) for name in ("WM_PROTOCOLS", "WM_DELETE_WINDOW"))
    for window in windows:
        window.change_property(protocols, Xatom.ATOM, 32, [delete])
    bar.dpy.sync()
    time.sleep(0.5)
    assert not menus(bar)
    xtest.fake_input(bar.dpy, X.MotionNotify, x=button(0)[0], y=button(0)[1])
    bar.dpy.sync()
    x, y, w, h = still_menus(bar, 1)[0]
    wait_for(lambda: "ff0000" in bar.pixels(x + w // 4 - 4, y + h // 2, 8, 8), "a picture of the first")
    bar.click(x + w // 2 - 2 - 8 - 12, y + 8 + 8 + 12)

    def asked():
        while bar.dpy.pending_events():
            e = bar.dpy.next_event()
            if e.type == X.ClientMessage and e.window == windows[0] and e.data[1][0] == delete:
                return True
        return False
    wait_for(asked, "asked to close")
    windows[0].destroy()
    wait_for(lambda: menus(bar) and menus(bar)[0][2] < w, "only the other one")
    xtest.fake_input(bar.dpy, X.MotionNotify, x=SCREEN[0] // 2, y=100)
    bar.dpy.sync()
    wait_for(lambda: not menus(bar), "it goes with the pointer")


@pytest.mark.parametrize("moves", [False, True], ids=["resting", "moved"])
def test_no_previews_over_a_game(bar, moves):
    """A game in full screen covers the taskbar with the pointer on its button; nobody tells the bar that it is gone."""
    game = bar.window("game", "One")
    button_x, button_y = button(0)
    xtest.fake_input(bar.dpy, X.MotionNotify, x=button_x, y=button_y)
    bar.dpy.sync()
    still_menus(bar, 1)  # they were there before
    state = bar.dpy.intern_atom("_NET_WM_STATE")
    bar.root.send_event(event.ClientMessage(window=game, client_type=state, data=(32, [1, bar.dpy.intern_atom("_NET_WM_STATE_FULLSCREEN"), 0, 2, 0])),
                        event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
    wait_for(lambda: bar.root.query_pointer().child.get_geometry().height == SCREEN[1], "over everything")
    if moves:
        game.warp_pointer(SCREEN[0] // 2, SCREEN[1] // 3)
    bar.dpy.sync()
    wait_for(lambda: not menus(bar), "they go with the taskbar")
    time.sleep(0.6)  # longer than it takes them to come
    assert not menus(bar), "and don't come back"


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
            e = bar.dpy.next_event()
            if e.type == X.ClientMessage and e.window == w:
                return e.data[1][0] == bar.dpy.intern_atom("WM_DELETE_WINDOW")
        return False
    wait_for(asked, "the request to close")


def test_right_click_on_start(bar):
    login = FakeLogin(bar.env["DBUS_SYSTEM_BUS_ADDRESS"])
    bar.click(*START, number=3)
    x, y, w, h = still_menus(bar, 1)[0]  # Office, desktop, sleep, restart, shut down
    assert y + h <= TOP, "it has to open above the bar"
    bar.move(x + 30, y + h // 10)
    x2, y2, w2, h2 = next(m for m in still_menus(bar, 2) if m[0] != x)
    bar.click(x2 + w2 // 2, y2 + h2 // 2)  # One, Three, Two
    wait_for(lambda: started(bar, "three") == 1, "the program")
    bar.click(*START, number=3)
    choose(bar, 2, 5)
    wait_for(lambda: login.asked() == ["Suspend"], "sleep")


def test_right_click_inside_the_start_screen(bar):
    """Beside the programs: a menu of the start screen, which stays."""
    def covered():
        return bar.pixels(SCREEN[0] - 4, 300, 2, 2) != {"000000"}
    bar.click(*START)
    wait_for(covered, "the start screen")
    bar.settled_pixels(0, 0, *SCREEN)
    before = len(menus(bar))
    bar.click(SCREEN[0] - 300, 560, number=3)
    wait_for(lambda: len(menus(bar)) == before + 1, "its menu")
    bar.settled_pixels(0, 0, *SCREEN)
    assert covered()
    bar.type_key("Escape")
    wait_for(lambda: len(menus(bar)) == before, "the menu is gone")
    assert covered(), "the start screen stays"
    bar.click(SCREEN[0] - 300, 560)
    time.sleep(0.4)
    assert covered(), "a click beside the programs doesn't close it"


def test_ends_with_a_menu_open(bar):
    bar.click(*START, number=3)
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


def test_the_programs_own_actions(bar):
    bar.window("three")
    wait_for(lambda: icon_at(bar, 2) == "0000ff", "a button")
    bar.click(*button(2), number=3)
    choose(bar, 0, 4)  # More, Three, keep, close
    wait_for(lambda: started(bar, "more") == 1, "the action")


def test_drag_moves_a_pinned_program(bar):
    (x, y), (x2, _) = button(0), button(1)
    bar.move(x, y)
    time.sleep(0.05)
    bar.press_button(True)
    bar.move(x + 20, y)
    bar.move(x2 + 5, y)
    wait_for(lambda: icon_at(bar, 0) == "00ff00", "the other one in its place")
    bar.press_button(False)
    conf = bar.tmp_path / "nexo/taskbar.conf"
    wait_for(lambda: conf.read_text(encoding="utf-8").endswith(
        "pinned=two.desktop\npinned=one.desktop\n"), "the order saved")
    assert started(bar, "one") == 0, "a drag is no click"


def test_small_taskbar_and_window_arrangement(bar):
    bar.start_settings()
    bar.setting("TaskbarFloats", ("b", False))
    wait_for(lambda: bar.prop(bar.root, "_NET_WORKAREA")[3] == TOP, "the bar at the edge")
    a, b = bar.window("aa"), bar.window("bb")
    empty = SCREEN[0] // 2, MIDDLE
    bar.click(*empty, number=3)
    choose(bar, 2, 9)  # cascade, stack, side by side, desktop, place, hiding, small, floating, seconds

    def rect(w):
        frame = bar.prop(w, "_NET_FRAME_EXTENTS")
        g, p = w.get_geometry(), bar.root.translate_coords(w, 0, 0)
        return (p.x - frame[0], p.y - frame[2], g.width + frame[0] + frame[1],
                g.height + frame[2] + frame[3])
    half = SCREEN[0] // 2
    wait_for(lambda: sorted([rect(a), rect(b)]) == [(0, 0, half, TOP), (half, 0, half, TOP)],
             "the windows side by side")
    bar.click(*empty, number=3)
    choose(bar, 6, 9)
    wait_for(lambda: bar.prop(bar.root, "_NET_WORKAREA")[3] == SCREEN[1] - 36, "a lower bar")
    assert bar.setting("TaskbarSmall") is True


def test_calendar(bar):
    clock, above = (SCREEN[0] - 60, MIDDLE), (SCREEN[0] - 200, TOP - 100, 150, 50)
    nothing = bar.pixels(*above)
    bar.click(*clock)
    wait_for(lambda: len(bar.pixels(*above)) > 3, "the days of the month")
    bar.click(200, 200)
    wait_for(lambda: bar.pixels(*above) == nothing, "it closed by a click elsewhere")


# --- the tray ------------------------------------------------------------------------

def tray_pixels(d):
    return d.pixels(SCREEN[0] - 420, TOP + 4, 400, HEIGHT - 8)


def place_of(d, colour):
    """Where in the bar something of this colour is."""
    x0, y, width = SCREEN[0] - 420, MIDDLE, 400
    data = d.root.get_image(x0, y, width, 1, X.ZPixmap, 0xFFFFFFFF).data
    for i in range(width):
        if data[i * 4:i * 4 + 3][::-1].hex() == colour:
            return x0 + i + 5, y
    return None


def test_icon_over_the_bus(bar):
    item = BusItem(bar.env["DBUS_SESSION_BUS_ADDRESS"])
    x, y = wait_for(lambda: place_of(bar, "00c8ff"), "the icon")
    bar.click(x, y)
    wait_for(lambda: item.called("Activate"), "the click")
    bar.click(x, y, number=2)
    wait_for(lambda: item.called("SecondaryActivate"), "the middle click")
    bar.click(x, y, number=4)
    wait_for(lambda: item.called("Scroll") == [(1, "vertical")], "the wheel")

    bar.click(x, y, number=3)
    menu = still_menus(bar, 1)[0]
    bar.click(menu[0] + 40, menu[1] + menu[3] - 15)
    wait_for(lambda: [b[:2] for b in item.called("Event")] == [(0, "opened"), (9, "clicked")],
             "the choice from its menu")

    item.change("NewIcon", IconPixmap=pixmap([255, 255, 100, 0]))
    wait_for(lambda: place_of(bar, "ff6400"), "the new icon")
    item.close()
    wait_for(lambda: not place_of(bar, "ff6400"), "no icon after the program ended")


def test_item_that_has_only_a_menu(bar):
    item = BusItem(bar.env["DBUS_SESSION_BUS_ADDRESS"], activate=False)
    bar.click(*wait_for(lambda: place_of(bar, "00c8ff"), "the icon"))
    still_menus(bar, 1)
    item.close()  # with its menu open
    bar.click(200, 200)
    wait_for(lambda: not place_of(bar, "00c8ff"), "no icon")


def test_calm_icons_hide_behind_the_arrow(bar):
    item = BusItem(bar.env["DBUS_SESSION_BUS_ADDRESS"], {"Status": ("s", "Passive")})
    wait_for(lambda: item.called("GetAll"), "the bar asking")
    time.sleep(0.2)
    assert not place_of(bar, "00c8ff")
    # To the left of the clock and the quick settings.
    arrow = next(x for x in range(SCREEN[0] - 106 - 40, SCREEN[0] - 300, -2)
                 if len(bar.pixels(x - 4, MIDDLE - 4, 4, 8)) > 1)
    bar.click(arrow - 2, MIDDLE)
    wait_for(lambda: place_of(bar, "00c8ff"), "the hidden icon")
    item.close()


def test_hostile_items(bar):
    address = bar.env["DBUS_SESSION_BUS_ADDRESS"]
    huge = ("a(iiay)", [(2**31 - 1, 2**31 - 1, b"x"), (-1, 5, b""), (0, 0, b""), (300, 300, b"y")])
    items = [BusItem(address, p) for p in (
        {"IconPixmap": huge}, {"IconPixmap": ("s", "no")}, {"Menu": ("s", "not a path")},
        {"Title": ("i", 5), "Status": ("as", [])}, {"IconName": ("s", "x" * 5000)},
        {"IconThemePath": ("s", "/" + "y" * 5000), "ToolTip": ("(s)", ("",))})]
    wait_for(lambda: all(i.called("GetAll") for i in items), "all asked")
    for i in items:
        i.change("NewStatus")
    good = BusItem(address)
    wait_for(lambda: place_of(bar, "00c8ff"), "a sane icon beside them")
    for i in [*items, good]:
        i.close()
    wait_for(lambda: not place_of(bar, "00c8ff"), "all gone")


def test_embedded_icon(bar):
    w = embed(bar, 0xAA00FF)
    x, y = wait_for(lambda: place_of(bar, "aa00ff"), "the icon")
    assert w.get_geometry().width == 20, "it gets the size the bar has for it"
    w.configure(width=300, height=300)
    bar.dpy.sync()
    time.sleep(0.1)
    assert w.get_geometry().width == 20
    bar.click(x, y)
    wait_for(lambda: any(bar.dpy.next_event().type == X.ButtonPress
                         for _ in range(bar.dpy.pending_events())), "the click in the icon")
    second = embed(bar, 0x00AA55)
    wait_for(lambda: place_of(bar, "00aa55") and place_of(bar, "aa00ff"), "both")
    second.destroy()
    bar.dpy.sync()
    wait_for(lambda: not place_of(bar, "00aa55"), "one left")
    bar.program.terminate()
    assert bar.program.wait(5) == 0
    wait_for(lambda: w.query_tree().parent.id not in (0, None), "it to survive the bar")


# --- the start screen ------------------------------------------------------------------

def start_open(d):
    """Whether it covers the whole screen, the taskbar too."""
    return d.pixels(3, SCREEN[1] - 3, 1, 1) == d.pixels(3, 3, 1, 1) and \
        d.pixels(3, 3, 1, 1) != {"000000"}


def leave_the_bar(d):
    """It stays over the start screen while the pointer is on it."""
    xtest.fake_input(d.dpy, X.MotionNotify, x=SCREEN[0] // 2, y=20)
    d.dpy.sync()


@pytest.fixture
def start(bar):
    bar.click(*START)
    leave_the_bar(bar)
    wait_for(lambda: start_open(bar), "the start screen")
    wait_for(lambda: "ff0000" in bar.pixels(64, 128, 304, 148), "its tiles")
    return bar


def test_bar_over_the_start_screen(bar):
    """After a click on it, until the pointer goes."""
    bar.click(*START)
    wait_for(lambda: bar.pixels(3, 3, 1, 1) != {"000000"}, "the start screen")
    time.sleep(0.5)
    assert icon_at(bar, 0) == "ff0000", "the bar is still there"
    leave_the_bar(bar)
    wait_for(lambda: start_open(bar), "all of the start screen")
    xtest.fake_input(bar.dpy, X.MotionNotify, x=button(1)[0], y=MIDDLE)
    bar.dpy.sync()
    time.sleep(0.3)
    assert start_open(bar), "it doesn't come back by itself"
    bar.type_key("Escape")
    wait_for(lambda: icon_at(bar, 0) == "ff0000", "and is there without it")


def test_tile_of_the_desktop(bar):
    """It shows what was on the screen, and goes back there."""
    conf = bar.tmp_path / "nexo/start.conf"
    bar.program.terminate()
    bar.stop(bar.program)
    conf.write_text("pattern=plain\ntile=one.desktop wide\n", encoding="utf-8")  # as before there was one
    window = bar.window()
    window.configure(x=0, y=0, width=SCREEN[0], height=TOP)
    bar.start_taskbar()
    wait_for(lambda: icon_at(bar, 0) == "ff0000", "the taskbar drawn")
    bar.click(*START)
    leave_the_bar(bar)
    wait_for(lambda: "336699" in bar.pixels(64 + 100, 128 + 40, 100, 40), "the window in its picture")
    assert "desktop-offered=yes" in conf.read_text(encoding="utf-8")
    bar.click(64 + 150, 128 + 60)
    wait_for(lambda: bar.pixels(640, 400, 1, 1) == {"336699"}, "the window again")
    assert not started(bar, "one")


def test_tiles(start):
    assert "00ff00" in start.pixels(64, 128 + 156, 148, 148), "below the wide one"
    start.click(64 + 70, 128 + 156 + 70)
    wait_for(lambda: started(start, "two") == 1, "the program")
    wait_for(lambda: not start_open(start), "the start screen gone")


def order(d):
    lines = (d.tmp_path / "nexo/start.conf").read_text(encoding="utf-8").splitlines()
    return [line.split("=")[1] for line in lines if line.startswith("tile=")]


def mouse(d, kind, x=0, y=0):
    if kind == X.MotionNotify:
        xtest.fake_input(d.dpy, kind, x=x, y=y)
    else:
        xtest.fake_input(d.dpy, kind, 1)
    d.dpy.sync()


def test_hold_a_tile_to_move_it(start):
    """The wide one is first, the other below; then signs change and remove them."""
    def ids():
        return [tile.split(".")[0] for tile in order(start)]
    assert ids() == ["one", "gone", "two"]  # the program of the second isn't there
    mouse(start, X.MotionNotify, 64 + 40, 128 + 156 + 70)
    mouse(start, X.ButtonPress)
    time.sleep(0.8)  # longer than it has to be held
    for y in range(128 + 156 + 60, 128 + 60, -10):
        mouse(start, X.MotionNotify, 64 + 40, y)
    mouse(start, X.ButtonRelease)
    wait_for(lambda: ids() == ["two", "one", "gone"], "the other order saved")
    wait_for(lambda: "00ff00" in start.pixels(64, 128, 148, 148), "it is first now")
    assert not started(start, "two"), "not started by that"
    start.settled_pixels(0, 0, *SCREEN)
    start.click(64 + 40, 128 + 60)
    time.sleep(0.3)
    assert start_open(start) and not started(start, "two"), "nor by a click meanwhile"
    start.click(64 + 148 - 18, 128 + 148 - 20)  # medium to wide
    wait_for(lambda: order(start)[0] == "two.desktop wide at:0,0", "the size")
    start.settled_pixels(0, 0, *SCREEN)
    start.click(64 + 304 - 18, 128 + 18)
    wait_for(lambda: ids() == ["one", "gone"], "removed")
    start.type_key("Escape")
    start.settled_pixels(0, 0, *SCREEN)
    assert start_open(start), "that only ends the changes"
    start.type_key("Escape")
    wait_for(lambda: not start_open(start), "the start screen gone")


def test_typing_searches(start):
    start.type("THR")
    wait_for(lambda: "0000ff" in start.pixels(64, 128, 264, 48), "the program found")
    start.type_key("Return")
    wait_for(lambda: started(start, "three") == 1, "the program")
    wait_for(lambda: not start_open(start), "the start screen gone")


def test_all_programs_and_escape(start):
    start.click(100, SCREEN[1] - 40)
    wait_for(lambda: "0000ff" in start.pixels(64, 128, 264, 300), "all programs")
    start.type_key("Escape")
    wait_for(lambda: not start_open(start), "the start screen gone")
    start.type_key("Super_L")
    wait_for(lambda: start_open(start), "the start screen by the key")
    start.type_key("Super_L")
    wait_for(lambda: not start_open(start), "the start screen gone")


def pull(d, start, end):
    """A tile, in steps as a hand does."""
    mouse(d, X.MotionNotify, *start)
    mouse(d, X.ButtonPress)
    for i in range(1, 16):
        mouse(d, X.MotionNotify, *(a + (b - a) * i // 15 for a, b in zip(start, end, strict=True)))
        time.sleep(0.02)
    mouse(d, X.ButtonRelease)


def test_tiles_stay_where_they_are_put(start):
    """With free places between them, also when one goes and when the taskbar starts again."""
    unit = 78
    wait_for(lambda: sorted(order(start)) == ["gone.desktop medium", "one.desktop wide at:0,0", "two.desktop medium at:0,2"], "their places kept")
    pull(start, (64 + 40, 128 + 2 * unit + 40), (64 + 2 * unit + 50, 128 + 4 * unit + 30))  # not quite there
    wait_for(lambda: "two.desktop medium at:2,4" in order(start), "the new place")
    place = (64 + 2 * unit, 128 + 4 * unit, 148, 148)
    wait_for(lambda: "00ff00" in start.pixels(*place), "the tile in it")
    assert "one.desktop wide at:0,0" in order(start), "the other one stays"
    pull(start, (64 + 40, 128 + 40), (64 + 4 * unit + 32 + 40, 128 + 2 * unit + 40))  # to a column of its own
    wait_for(lambda: "one.desktop wide at:4,2" in order(start), "the second column")
    wait_for(lambda: "ff0000" in start.pixels(64 + 4 * unit + 32, 128 + 2 * unit, 304, 148), "the wide one in it")
    start.settled_pixels(0, 0, *SCREEN)
    assert "00ff00" in start.pixels(*place), "nothing fills what is free"
    before = order(start)
    start.program.terminate()
    start.stop(start.program)
    start.start_taskbar()
    wait_for(lambda: icon_at(start, 0) == "ff0000", "the taskbar drawn")
    start.click(*START)
    wait_for(lambda: "00ff00" in start.pixels(*place), "the same place")
    assert order(start) == before


def test_unpin_and_resize_tiles(start):
    conf = start.tmp_path / "nexo/start.conf"
    start.click(64 + 70, 128 + 156 + 70, number=3)
    choose(start, 0, 9)  # remove, size, colour, group, what is new, the program, taskbar, with the desktop, edit
    wait_for(lambda: "two" not in conf.read_text(encoding="utf-8"), "the tile removed")
    wait_for(lambda: "00ff00" not in start.pixels(64, 128 + 156, 148, 148), "gone")
    assert start_open(start), "it stays for more"


def test_another_window_closes_start(start):
    wait_for(start.active, "the start screen in use")
    w = start.root.create_window(0, 0, 200, 200, 0, X.CopyFromParent)
    w.map()
    start.root.send_event(event.ClientMessage(
        window=w, client_type=start.dpy.intern_atom("_NET_ACTIVE_WINDOW"),
        data=(32, [2, 0, 0, 0, 0])),
        event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
    wait_for(lambda: not start_open(start), "the start screen gone")


def test_tiles_have_colours(start):
    conf = start.tmp_path / "nexo/start.conf"
    assert "f4212e" in start.pixels(64, 128, 304, 148), "red, as the icon is"
    assert "00b07a" in start.pixels(64, 128 + 156, 148, 148), "green, as the icon is"
    start.click(64 + 70, 128 + 70, number=3)
    x, y, w, h = still_menus(start, 1)[0]
    start.click(x + w // 2, y + h * 5 // 16)  # remove, size, colour, and five more
    x2, y2, w2, h2 = next(m for m in still_menus(start, 2) if m[0] != x)
    start.click(x2 + w2 // 2, y2 + h2 * 5 // 18)  # like its icon, none, blue...
    wait_for(lambda: "one.desktop wide blue" in conf.read_text(encoding="utf-8"), "blue saved")
    wait_for(lambda: "1d8cf0" in start.pixels(64, 128, 304, 148), "a blue tile")


def test_groups_of_tiles(start):
    conf = start.tmp_path / "nexo/start.conf"
    start.click(64 + 70, 128 + 156 + 70, number=3)
    x, y, w, h = still_menus(start, 1)[0]
    start.click(x + w // 2, y + h * 7 // 16)
    x2, y2, w2, h2 = next(m for m in still_menus(start, 2) if m[0] != x)
    start.click(x2 + w2 // 2, y2 + h2 * 3 // 4)  # the only group, and a new one
    wait_for(lambda: not menus(start), "the menus gone")
    start.settled_pixels(0, 0, *SCREEN)
    start.type("Games")
    start.type_key("Return")
    wait_for(lambda: "group=Games\ntile=two.desktop" in conf.read_text(encoding="utf-8"), "the group saved")
    second = 64 + 4 * 78 + 32  # a column of its own, below its name
    wait_for(lambda: "00ff00" in start.pixels(second, 128 + 40, 148, 148), "the tile in it")
    assert start_open(start)
    start.settled_pixels(0, 0, *SCREEN)
    start.click(second + 30, 128 + 16)
    choose(start, 1, 2)  # rename it, join it with the one before
    wait_for(lambda: "group=" not in conf.read_text(encoding="utf-8"), "one group again")
    wait_for(lambda: "00ff00" in start.pixels(second, 128, 148, 148), "the tile stays in its column")


def test_bookmark_of_an_address(start):
    (start.tmp_path / "bin").mkdir(exist_ok=True)
    start.click(900, 600, number=3)
    x, y, w, _ = still_menus(start, 1)[0]
    start.click(x + w // 2, y + 2 * 32 + 16)  # all programs, move the tiles, a new bookmark
    x2, y2, w2, h2 = next(m for m in still_menus(start, 2) if m[0] != x)
    start.click(x2 + w2 // 2, y2 + h2 * 3 // 4)
    wait_for(lambda: not start_open(start), "it makes room")
    wait_for(start.active, "the form")
    start.settled_pixels(0, 0, *SCREEN)
    start.type("nexo.test/a")
    start.type_key("Return")
    wait_for(lambda: order(start)[-1] == "nexo-bookmark-1.desktop medium", "the tile")
    wait_for(lambda: start_open(start), "the start screen with it")
    entry = Path(start.env["XDG_DATA_HOME"]) / "applications/nexo-bookmark-1.desktop"
    text = entry.read_text(encoding="utf-8")
    assert 'Exec=xdg-open "https://nexo.test/a"' in text and "Name=nexo.test/a" in text
    start.settled_pixels(0, 0, *SCREEN)
    start.click(64 + 156 + 70, 128 + 156 + 70, number=3)
    choose(start, 0, 6)  # remove, size, colour, group, what is new, edit
    wait_for(lambda: not entry.exists(), "gone")


def edit_form(d, x, y, entry, count):
    """Opens the form of the program there, by the entry in its menu; returns where the form is."""
    d.settled_pixels(0, 0, *SCREEN)
    d.click(x, y, number=3)
    choose(d, entry, count)
    return form(d)


def form(d):
    wait_for(lambda: not start_open(d), "it makes room")
    window = d.dpy.create_resource_object("window", wait_for(d.active, "the form"))
    d.settled_pixels(0, 0, *SCREEN)
    at = window.translate_coords(d.root, 0, 0)
    size = window.get_geometry()
    return -at.x, -at.y, size.width, size.height


def test_edit_a_program(start):
    """Another name and a built-in picture, and back. The system's entry stays as it is."""
    ours = Path(start.env["XDG_DATA_HOME"]) / "applications/two.desktop"
    system = start.tmp_path / "system/applications/two.desktop"
    system.parent.mkdir(parents=True)
    before = ours.read_text(encoding="utf-8")
    ours.rename(system)
    start.program.terminate()
    start.stop(start.program)
    start.env["XDG_DATA_DIRS"] = str(system.parent.parent)
    start.start_taskbar()
    wait_for(lambda: icon_at(start, 0) == "ff0000", "the taskbar drawn")
    start.click(*START)
    leave_the_bar(start)
    wait_for(lambda: start_open(start), "the start screen")
    two = 64 + 70, 128 + 156 + 70
    x, y, w, h = edit_form(start, *two, 8, 9)
    editor = start.active()
    start.type("Zwei")
    start.type_key("Tab")
    start.type("Words")
    start.click(x + 250, y + 50)
    wait_for(lambda: start.active() not in (None, 0, editor), "the pictures")
    start.settled_pixels(0, 0, *SCREEN)
    start.type("rocket")
    start.settled_pixels(0, 0, *SCREEN)
    left, top, _, _ = form(start)
    start.click(left + 50, top + 120)
    start.type_key("Return")
    wait_for(lambda: start.active() == editor, "chosen")
    start.settled_pixels(0, 0, *SCREEN)
    start.click(x + w - 50, y + h - 40)
    wait_for(ours.exists, "the user's own entry")
    text = ours.read_text(encoding="utf-8")
    assert "Name=Zwei" in text and "Comment=Words" in text and "Icon=nexo-program-rocket" in text, text
    assert system.read_text(encoding="utf-8") == before
    wait_for(lambda: start_open(start), "the start screen again")
    wait_for(lambda: "00ff00" not in start.pixels(64, 128 + 156, 148, 148), "the other picture")
    x, y, w, h = edit_form(start, *two, 8, 9)
    start.click(x + w // 2, y + h - 110)  # the key for going back is above the last ones
    wait_for(lambda: not ours.exists(), "the changes gone")
    wait_for(lambda: start_open(start) and "00ff00" in start.pixels(64, 128 + 156, 148, 148), "as before")


def test_hide_a_program_and_show_it_again(start):
    entry = Path(start.env["XDG_DATA_HOME"]) / "applications/two.desktop"
    before = entry.read_text(encoding="utf-8")
    x, y, w, h = edit_form(start, 64 + 70, 128 + 156 + 70, 8, 9)
    start.click(x + 40, y + h - 110)  # the last switch
    start.click(x + w - 50, y + h - 40)
    wait_for(lambda: "NoDisplay=true" in entry.read_text(encoding="utf-8"), "hidden")
    wait_for(lambda: start_open(start), "the start screen again")
    start.settled_pixels(0, 0, *SCREEN)
    start.click(900, 500, number=3)
    x, y, w, _ = still_menus(start, 1)[0]
    start.click(x + w // 2, y + 4 * 32 + 16)  # programs, move, bookmark, new, hidden
    x2, y2, w2, h2 = next(m for m in still_menus(start, 2) if m[0] != x)
    start.click(x2 + w2 // 2, y2 + h2 // 2)
    wait_for(lambda: entry.read_text(encoding="utf-8") == before, "as it was before")


def test_new_program(start):
    start.click(900, 500, number=3)
    x, y, w, _ = still_menus(start, 1)[0]
    start.click(x + w // 2, y + 3 * 32 + 16)
    form(start)
    start.type("Mine")
    start.type_key("Return")
    time.sleep(0.3)
    assert not start_open(start), "without a command it can't be added"
    start.type_key("Tab")
    start.type_key("Tab")
    start.type("sh -c :")
    start.type_key("Return")
    wait_for(lambda: order(start)[-1] == "nexo-program-1.desktop medium", "its tile")
    text = (Path(start.env["XDG_DATA_HOME"]) / "applications/nexo-program-1.desktop").read_text(encoding="utf-8")
    assert "Name=Mine" in text and "Exec=sh -c :" in text


def test_ends_while_a_program_is_edited(start):
    edit_form(start, 64 + 70, 128 + 156 + 70, 8, 9)
    start.program.terminate()
    assert start.program.wait(5) == 0


def test_the_user_with_picture_and_menu(start):
    start.keys("Escape")
    wait_for(lambda: not start_open(start), "closed")
    png(start.tmp_path / ".face", [["12ab34"] * 40] * 40)
    told = start.tmp_path / "page"
    program = start.tmp_path / "settings"
    program.write_text(f'#!/bin/sh\necho "$1" > "{told}"\n', encoding="utf-8")
    program.chmod(0o755)
    (Path(start.env["XDG_DATA_HOME"]) / "applications/org.nexodesktop.Settings.desktop").write_text(
        f"[Desktop Entry]\nType=Application\nName=Settings\nExec={program}\n", encoding="utf-8")
    start.click(*START)
    leave_the_bar(start)
    wait_for(lambda: start_open(start), "the start screen")
    top = (500, 40, 500, 44)
    wait_for(lambda: "12ab34" in start.pixels(*top), "the picture that is there now")
    data = start.root.get_image(500, 62, 500, 1, X.ZPixmap, 0xFFFFFFFF).data
    x = next(i // 4 for i in range(0, len(data), 4) if data[i:i + 3][::-1].hex() == "12ab34")
    start.click(500 + x + 8, 62)
    x, y, w, _ = still_menus(start, 1)[0]
    start.click(x + w // 2, y + 18)
    wait_for(lambda: told.exists() and told.read_text(encoding="utf-8") == "--page=accounts\n", "the page about accounts")


def test_pattern_and_colour(start):
    conf = start.tmp_path / "nexo/start.conf"
    style = SCREEN[0] - 64 - 44 - 22, 62
    before = start.pixels(0, 0, 60, SCREEN[1])
    assert len(before) == 1, "plain"
    start.click(*style)
    left, top = SCREEN[0] - 472, 88
    wait_for(lambda: "00b07a" in start.pixels(left, top, 470, 290), "the colours")
    start.click(left + 170, top + 80)  # the second picture
    wait_for(lambda: "pattern=waves" in conf.read_text(encoding="utf-8"), "the pattern saved")
    wait_for(lambda: len(start.pixels(0, 0, 60, SCREEN[1])) > 5, "waves")
    start.click(left + 95, top + 256)  # the second colour
    wait_for(lambda: "background=blue" in conf.read_text(encoding="utf-8"), "the colour saved")
    wait_for(lambda: not before & start.pixels(0, 0, 60, SCREEN[1]), "another ground")
    assert "f4212e" in start.pixels(64, 128, 304, 148), "the tiles are still there"
    start.click(300, 700)
    wait_for(lambda: "00b07a" not in start.pixels(left + 200, top, 270, 38), "the choice closed")
    time.sleep(0.2)
    assert "f4212e" in start.pixels(64, 128, 304, 148), "that click was only for the choice"


def test_floats(bar):
    """By the setting, with room at all sides; windows keep clear of it."""
    bar.start_settings()
    floating = SCREEN[1] - HEIGHT - 8
    wait_for(lambda: bar.prop(bar.root, "_NET_WORKAREA")[3] == floating, "room below it")
    wait_for(lambda: bar.pixels(200, SCREEN[1] - 4, 100, 1) == {"000000"}, "the ground below it")
    assert bar.pixels(2, floating + 20, 1, 1) == {"000000"}, "and beside it"
    bar.setting("TaskbarFloats", ("b", False))
    wait_for(lambda: bar.prop(bar.root, "_NET_WORKAREA")[3] == TOP, "at the edge again")
    wait_for(lambda: bar.pixels(200, SCREEN[1] - 4, 1, 1) != {"000000"}, "down to the edge")


# --- notifications nobody has seen ---------------------------------------------------

def lit(d):
    """Something red in the clock's corner."""
    data = d.pixels(SCREEN[0] - 110, TOP, 100, 14)
    return any(int(c[:2], 16) > 180 and int(c[2:4], 16) < 110 and int(c[4:], 16) < 130 for c in data)


def test_missed_notifications_above_the_calendar(bar):
    taskbar = bar.program
    bar.start_notify()
    notify, bar.program = bar.program, taskbar
    clock = (SCREEN[0] - 60, MIDDLE)
    bar.click(*clock)
    calendar = still_menus(bar, 1)[0]
    bar.click(200, 200)
    still_menus(bar, 0)
    assert not lit(bar)
    for title, entry in (("First", "one"), ("Second", "two")):
        bar.notify(title, "Text", timeout=1000, hints={"desktop-entry": ("s", entry)})
        bar.program = notify
        bar.settled(1)
        bar.settled(0)
        bar.program = taskbar
    wait_for(lambda: lit(bar), "a light at the clock")
    bar.click(*clock)
    x, y, w, h = still_menus(bar, 1)[0]
    assert w == calendar[2] and h > calendar[3] + 100 and y + h == calendar[1] + calendar[3]
    wait_for(lambda: not lit(bar), "seen now")
    bar.click(x + 100, y + 12 + 36 + 25)  # the newest is first; its program doesn't run
    wait_for(lambda: started(bar, "two") == 1, "the program started")
    still_menus(bar, 0)
    bar.click(*clock)
    x, y, w, h2 = still_menus(bar, 1)[0]
    assert h2 < h, "one less"
    bar.click(x + w - 50, y + 12 + 16)  # remove all
    wait_for(lambda: still_menus(bar, 1)[0][3] == calendar[3], "only the calendar")


def used_time(program):
    """Seconds of the processor that it has taken."""
    fields = Path(f"/proc/{program.pid}/stat").read_text(encoding="utf-8").rsplit(")", 1)[1].split()
    return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")


def test_many_long_notifications(bar):
    """While the panel is open it has the mouse of the whole screen: it must not be busy with long texts."""
    taskbar = bar.program
    bar.start_notify()
    bar.program = taskbar
    text = "zażółć gęślą jaźń " * 150  # about what nexo-notify keeps of one
    for i in range(54):  # four are shown, the others wait
        bar.notify(f"Title {i}", text, hints={"desktop-entry": ("s", "one")})
    wait_for(lambda: lit(bar), "a light at the clock")
    clock = (SCREEN[0] - 60, MIDDLE)
    before = used_time(taskbar)
    bar.click(*clock)
    x, y, w, h = still_menus(bar, 1)[0]
    bar.settled_pixels(x, y, w, h)
    for i in range(20):  # others come meanwhile, and the list is scrolled
        bar.notify(f"Later {i}", text, hints={"desktop-entry": ("s", "one")})
        bar.click(x + 100, y + 120, 5)
    bar.settled_pixels(x, y, w, h)
    assert used_time(taskbar) - before < 3, "it was busy"
    start = time.monotonic()
    bar.click(200, 200)
    still_menus(bar, 0)
    assert time.monotonic() - start < 2, "it goes at once"


def test_start_appears_from_below(bar):
    """It is see-through and a little lower at first, and in its place and solid in the end."""
    bar.start([os.environ["NEXO_COMPOSITOR"]])
    owner = bar.dpy.intern_atom("_NET_WM_CM_S0")
    wait_for(lambda: bar.dpy.get_selection_owner(owner) != X.NONE, "the compositor")
    time.sleep(0.3)
    bar.click(*START)
    leave_the_bar(bar)
    seen, end = [], time.monotonic() + 1
    while time.monotonic() < end:
        colour = next(iter(bar.pixels(3, 400, 1, 1)))
        if not seen or seen[-1] != colour:
            seen.append(colour)
    assert len(seen) > 2, f"it was there at once: {seen}"
    assert start_open(bar), "it covers the screen"
    bar.type_key("Escape")
    wait_for(lambda: not start_open(bar), "the start screen gone")


def moving(d, seconds=0.25):
    """Different pictures of the middle of the start screen, one after the other."""
    seen, end = [], time.monotonic() + seconds
    while time.monotonic() < end:
        now = d.root.get_image(64, 200, 300, 300, X.ZPixmap, 0xFFFFFFFF).data
        if not seen or seen[-1] != now:
            seen.append(now)
    return seen


ALL_PROGRAMS = 64 + 40, SCREEN[1] - 38


def test_all_programs_slide_in_and_back(start):
    start.settled_pixels(0, 0, *SCREEN)
    before = start.root.get_image(0, 128, SCREEN[0], 500, X.ZPixmap, 0xFFFFFFFF).data
    start.click(*ALL_PROGRAMS)
    assert len(moving(start)) > 4, "it comes little by little"
    start.settled_pixels(0, 0, *SCREEN)
    start.click(64 + 100, 128 + 40 + 24)  # the first one, where it always was
    wait_for(lambda: not start_open(start), "a program started")
    start.click(*START)
    leave_the_bar(start)
    start.settled_pixels(0, 0, *SCREEN)
    start.click(*ALL_PROGRAMS)
    time.sleep(0.05)
    start.click(*ALL_PROGRAMS)  # before it has come
    start.move(700, 700)
    start.settled_pixels(0, 0, *SCREEN)
    assert start.root.get_image(0, 128, SCREEN[0], 500, X.ZPixmap, 0xFFFFFFFF).data == before, "the tiles in their places"


def test_all_programs_at_once(start):
    start.start_settings()
    start.setting("StartMotion", ("s", "nowhere"))
    time.sleep(0.3)
    start.settled_pixels(0, 0, *SCREEN)
    start.click(*ALL_PROGRAMS)
    assert len(moving(start)) <= 3


def test_workspaces_on_start(bar):
    """They are shown with their windows, and a click goes there. Start stays."""
    def current():
        return bar.prop(bar.root, "_NET_CURRENT_DESKTOP")[0]
    bar.window("one")
    count = bar.prop(bar.root, "_NET_NUMBER_OF_DESKTOPS")[0]
    bar.click(*START)
    leave_the_bar(bar)
    wait_for(lambda: start_open(bar), "the start screen")
    bar.settled_pixels(0, 0, *SCREEN)
    wide = 52 * SCREEN[0] // SCREEN[1]
    left = SCREEN[0] - 64 - count * (wide + 8) + 8
    assert "ff0000" in bar.pixels(left, SCREEN[1] - 66, wide, 52), "the window with its icon"
    assert "ff0000" not in bar.pixels(left + wide + 8, SCREEN[1] - 66, wide, 52), "not on the next one"
    bar.click(left + wide + 8 + wide // 2, SCREEN[1] - 40)
    wait_for(lambda: current() == 1, "the second workspace")
    time.sleep(0.5)
    assert start_open(bar), "it stays"
    bar.click(left + wide // 2, SCREEN[1] - 40)
    wait_for(lambda: current() == 0, "the first one again")
    time.sleep(0.5)
    assert start_open(bar)


def dots(d):
    """Where the dots for the workspaces are: the ends of each on the bar, from the left."""
    from_x = SCREEN[0] // 2
    row = [d.pixels(x, MIDDLE, 1, 1) for x in range(from_x, SCREEN[0])]
    ground = d.pixels(from_x, MIDDLE - 12, 1, 1)
    runs, start = [], None
    for x, colour in enumerate(row, from_x):
        if colour != ground and start is None:
            start = x
        elif colour == ground and start is not None:
            runs.append((start, x))
            start = None
    return runs[:4]


def test_workspaces_on_the_bar(bar):
    """A dot for each: the one in use is longer. A click or the wheel goes there."""
    def current():
        return bar.prop(bar.root, "_NET_CURRENT_DESKTOP")[0]

    def longest():
        wide = [end - start for start, end in dots(bar)]
        return wide.index(max(wide)) if len(set(wide)) == 2 else None
    assert bar.prop(bar.root, "_NET_NUMBER_OF_DESKTOPS")[0] == 4
    leave_the_bar(bar)
    wait_for(lambda: longest() == 0, "the dots, and the first in use")
    middle = lambda number: sum(dots(bar)[number]) // 2  # noqa: E731
    bar.click(middle(2), MIDDLE)
    wait_for(lambda: current() == 2 and longest() == 2, "the third workspace")
    third = middle(2)
    bar.click(third, MIDDLE, number=4)
    wait_for(lambda: current() == 1 and longest() == 1, "the one before, with the wheel")
    bar.click(third, MIDDLE, number=5)
    wait_for(lambda: current() == 2, "the next one")


def icon_width(d, colour, x, y, w, h):
    """How wide the icon in this colour is there."""
    return sum(colour in d.pixels(at, y, 1, h) for at in range(x, x + w, 2)) * 2


def test_live_tiles(bar):
    """The tile of a player shows what it plays; another stays as it was, and so does one that is told to."""
    from test_music import Player
    player = Player(bar.env["DBUS_SESSION_BUS_ADDRESS"], entry="one")
    try:
        bar.click(*START)
        leave_the_bar(bar)
        wait_for(lambda: start_open(bar), "the start screen")
        wide = 64, 128, 304, 148
        wait_for(lambda: 20 < icon_width(bar, "ff0000", *wide) < 36, "a small icon, for the song beside it")
        assert icon_width(bar, "00ff00", 64, 128 + 156, 148, 148) > 48, "nothing new here"
        player.set_status("Stopped")
        wait_for(lambda: icon_width(bar, "ff0000", *wide) > 48, "the large icon again")
        player.set_status("Playing")
        wait_for(lambda: icon_width(bar, "ff0000", *wide) < 36, "and the song")
        bar.settled_pixels(0, 0, *SCREEN)
        bar.click(64 + 40, 128 + 60, number=3)
        choose(bar, 4, 9)  # remove, size, colour, group, what is new
        wait_for(lambda: icon_width(bar, "ff0000", *wide) > 48, "never any more")
        assert "one.desktop wide still at:0,0" in order(bar)
    finally:
        player.close()


def test_weather_tile(bar):
    """Without a place it says so, and a press on it does no harm."""
    (bar.tmp_path / "nexo/start.conf").write_text(
        "pattern=plain\ndesktop-offered=yes\ntile=nexo:weather.desktop wide\n", encoding="utf-8")
    bar.program.terminate()
    bar.stop(bar.program)
    bar.start_taskbar()
    bar.click(*START)
    leave_the_bar(bar)
    wait_for(lambda: start_open(bar), "the start screen")
    bar.settled_pixels(0, 0, *SCREEN)
    assert len(bar.pixels(64 + 8, 128 + 44, 200, 30)) > 3, "its text"
    bar.click(64 + 150, 128 + 60)
    wait_for(lambda: not start_open(bar), "it goes")
    assert bar.program.poll() is None

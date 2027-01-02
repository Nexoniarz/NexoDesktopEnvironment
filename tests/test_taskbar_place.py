# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The taskbar at every edge of the screen, small or not, and how it hides."""

import time

import pytest
from conftest import SCREEN, wait_for
from test_taskbar import bar, menus, started, still_menus  # noqa: F401 (a fixture)
from Xlib import X, error

THICK, THIN, ROOM, STRIP = 48, 36, 8, 2
EDGES = ("bottom", "top", "left", "right")


def rect(d):
    """The taskbar's own window: x, y, width, height."""
    dock = d.dpy.intern_atom("_NET_WM_WINDOW_TYPE_DOCK")
    for i in d.prop(d.root, "_NET_CLIENT_LIST") or []:
        w = d.dpy.create_resource_object("window", i)
        if dock in (d.prop(w, "_NET_WM_WINDOW_TYPE") or []):
            g, p = w.get_geometry(), d.root.translate_coords(w, 0, 0)
            return p.x, p.y, g.width, g.height
    return None


def expected(edge, thick, room=0):
    width, height = SCREEN
    return {"bottom": (room, height - thick - room, width - 2 * room, thick),
            "top": (room, room, width - 2 * room, thick),
            "left": (room, room, thick, height - 2 * room),
            "right": (width - thick - room, room, thick, height - 2 * room)}[edge]


def work_area(edge, taken):
    width, height = SCREEN
    return {"bottom": [0, 0, width, height - taken], "top": [0, taken, width, height - taken],
            "left": [taken, 0, width - taken, height], "right": [0, 0, width - taken, height]}[edge]


def on_bar(edge, along, thick=THICK):
    """A point in the middle of the bar, this far from its beginning, or from its end."""
    x, y, w, h = expected(edge, thick)
    if edge in ("left", "right"):
        return x + thick // 2, along % h
    return along % w, y + thick // 2


def overlap(a, b):
    return a[0] < b[0] + b[2] and b[0] < a[0] + a[2] and a[1] < b[1] + b[3] and b[1] < a[1] + a[3]


def away(edge):
    """At the side of the screen where the bar isn't, and in no corner."""
    return {"bottom": (600, 200), "top": (600, 600), "left": (900, 400), "right": (300, 400)}[edge]


@pytest.fixture
def placed(bar):  # noqa: F811
    bar.start_settings()
    bar.move(600, 400)

    def place(edge="bottom", small=False, floats=False, hiding="never"):
        bar.setting("TaskbarFloats", ("b", floats))
        bar.setting("TaskbarSmall", ("b", small))
        bar.setting("TaskbarHiding", ("s", hiding))
        bar.setting("TaskbarEdge", ("s", edge))
        if hiding == "never":
            goal = expected(edge, THIN if small else THICK, ROOM if floats else 0)
            wait_for(lambda: rect(bar) == goal, f"the bar at {goal}")
        return bar
    return place


@pytest.mark.parametrize("edge", EDGES)
def test_every_edge(placed, edge):
    d = placed(edge)
    wait_for(lambda: d.prop(d.root, "_NET_WORKAREA")[:4] == work_area(edge, THICK), "the room it takes")
    d.settled_pixels(0, 0, *SCREEN)
    first, second = on_bar(edge, 56 + 24), on_bar(edge, 56 + 52 + 24)
    assert "ff0000" in d.pixels(*first, 1, 1) and "00ff00" in d.pixels(*second, 1, 1), "its programs"
    d.click(*second)
    wait_for(lambda: started(d, "two") == 1, "the program")

    d.click(*first, number=3)
    menu = still_menus(d, 1)[0]
    assert not overlap(menu, rect(d)), f"the menu {menu} beside the bar"
    d.type_key("Escape")
    wait_for(lambda: not menus(d), "no menu")

    clock = on_bar(edge, -40)
    d.click(*clock)
    calendar = still_menus(d, 1)[0]
    assert not overlap(calendar, rect(d)), f"the calendar {calendar} beside the bar"
    assert calendar[0] >= 0 and calendar[1] >= 0 and calendar[0] + calendar[2] <= SCREEN[0] and \
        calendar[1] + calendar[3] <= SCREEN[1], "all of it on the screen"
    d.click(*clock)
    wait_for(lambda: not menus(d), "no calendar")

    d.keys("Super_L", "a")
    panel = still_menus(d, 1)[0]
    assert not overlap(panel, rect(d)), f"the quick settings {panel} beside the bar"
    d.type_key("Escape")


@pytest.mark.parametrize("edge", EDGES)
def test_small_and_floating(placed, edge):
    d = placed(edge, small=True)
    wait_for(lambda: d.prop(d.root, "_NET_WORKAREA")[:4] == work_area(edge, THIN), "less room")
    placed(edge, floats=True)
    wait_for(lambda: d.prop(d.root, "_NET_WORKAREA")[:4] == work_area(edge, THICK + ROOM), "room around it")


def test_moved_from_its_menu(placed):
    d = placed()
    d.click(640, SCREEN[1] - 24, number=3)
    x, y, w, h = still_menus(d, 1)[0]  # cascade, stack, side by side, desktop, place, hiding, small, floating, seconds
    d.move(x + w // 2, y + int(h * 4.5 / 9))
    x2, y2, w2, h2 = next(m for m in still_menus(d, 2) if m[2:] != (w, h))
    d.click(x2 + w2 // 2, y2 + int(h2 * 2.5 / 4))
    wait_for(lambda: d.setting("TaskbarEdge") == "left", "the setting")
    wait_for(lambda: rect(d) == expected("left", THICK), "the bar on the left")


@pytest.mark.parametrize("floats", (False, True))
@pytest.mark.parametrize("edge", EDGES)
def test_hides_when_not_in_use(placed, edge, floats):
    d = placed(edge, floats=floats, hiding="always")
    d.move(*away(edge))
    strip, whole = expected(edge, STRIP), expected(edge, THICK, ROOM if floats else 0)
    wait_for(lambda: rect(d) == strip, "a strip")
    wait_for(lambda: d.prop(d.root, "_NET_WORKAREA")[:4] == [0, 0, *SCREEN], "all room for the windows")
    x, y, w, h = strip
    d.move(x + (w - 1 if w > 2 else 0) // 2, y + (h - 1 if h > 2 else 0) // 2)
    wait_for(lambda: rect(d) == whole, "the bar under the pointer")
    time.sleep(0.8)
    assert rect(d) == whole, "it stays while the pointer is there"
    d.move(*away(edge))
    wait_for(lambda: rect(d) == strip, "a strip again")


def test_stays_while_something_is_open(placed):
    d = placed(hiding="always")
    d.move(600, 200)
    wait_for(lambda: rect(d) == expected("bottom", STRIP), "a strip")
    d.keys("Super_L", "a")
    still_menus(d, 1)
    wait_for(lambda: rect(d) == expected("bottom", THICK), "the bar with the quick settings")
    time.sleep(0.8)
    assert rect(d) == expected("bottom", THICK)
    d.type_key("Escape")
    wait_for(lambda: rect(d) == expected("bottom", STRIP), "a strip after that")


def test_makes_room_for_windows(placed):
    d = placed(hiding="smart")
    strip, whole = expected("bottom", STRIP), expected("bottom", THICK)
    d.move(600, 200)
    wait_for(lambda: d.prop(d.root, "_NET_WORKAREA")[:4] == [0, 0, *SCREEN], "all room for the windows")
    time.sleep(0.8)
    assert rect(d) == whole, "nothing is in its way"
    w = d.window("one")
    w.configure(x=100, y=100)
    d.dpy.sync()
    time.sleep(0.8)
    assert rect(d) == whole, "nor is this window"
    w.configure(x=100, y=SCREEN[1] - 320)
    d.dpy.sync()
    wait_for(lambda: rect(d) == strip, "room for the window")
    w.configure(x=100, y=100)
    d.dpy.sync()
    wait_for(lambda: rect(d) == whole, "the bar again")
    w.configure(width=500, height=SCREEN[1] - 130)
    d.dpy.sync()
    wait_for(lambda: rect(d) == strip, "room for the larger window")
    d.move(640, SCREEN[1] - 1)
    wait_for(lambda: rect(d) == whole, "the bar above the window for the pointer")
    d.move(600, 200)
    wait_for(lambda: rect(d) == strip, "a strip again")
    d.keys("Super_L", "d")  # the desktop
    wait_for(lambda: d.prop(d.root, "_NET_SHOWING_DESKTOP") == [1], "the desktop")
    wait_for(lambda: rect(d) == whole, "the bar: no window is seen")
    d.keys("Super_L", "d")
    wait_for(lambda: rect(d) == strip, "a strip again")
    w.destroy()
    d.dpy.sync()
    wait_for(lambda: rect(d) == whole, "the bar: the window is closed")
    d.setting("TaskbarHiding", ("s", "never"))
    wait_for(lambda: d.prop(d.root, "_NET_WORKAREA")[:4] == work_area("bottom", THICK), "its own room")


def test_shows_who_wants_attention(placed):
    d = placed(hiding="always")
    w = d.window("one")
    d.window("two")
    d.move(600, 200)
    wait_for(lambda: rect(d) == expected("bottom", STRIP), "a strip")
    w.set_wm_hints(flags=1 << 8)  # urgent
    d.dpy.sync()
    wait_for(lambda: rect(d) == expected("bottom", THICK), "the bar for the window that calls")


def test_tray_goes_with_it(placed):
    from tray_programs import embed
    d = placed()
    icon = embed(d, 0xAA00FF)
    for edge in ("left", "right", "top"):
        placed(edge)

        def seen(edge=edge):
            try:
                at = d.root.translate_coords(icon, 10, 10)
            except error.XError:
                return False
            x, y, w, h = expected(edge, THICK)
            return x <= at.x < x + w and y <= at.y < y + h and d.pixels(at.x, at.y, 1, 1) == {"aa00ff"}
        wait_for(seen, f"the icon in the bar at the {edge}")
    assert icon.get_attributes().map_state == X.IsViewable


def test_seconds_on_the_clock(bar):
    """Something changes each second, and only when that is asked for."""
    bar.start_settings()
    clock = (SCREEN[0] - 130, SCREEN[1] - 48, 110, 48)

    def picture():
        return bar.root.get_image(*clock, X.ZPixmap, 0xFFFFFFFF).data
    for on in (True, False):
        bar.setting("TaskbarSeconds", ("b", on))
        time.sleep(1.2)
        seen = set()
        for _ in range(12):
            seen.add(picture())
            time.sleep(0.2)
        assert (len(seen) >= 2) if on else len(seen) <= 2, "a minute may have begun meanwhile"

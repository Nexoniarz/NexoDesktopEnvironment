# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""A low screen: every window has to fit, and what doesn't fit into a window has to scroll."""

import os

import pytest
from conftest import Desktop, wait_for
from system_services import NetworkManager
from test_taskbar import menus, still_menus
from web_server import Server

SCREEN = (1024, 480)
BAR = 48


@pytest.fixture
def weather():
    s = Server()
    yield s
    s.close()


@pytest.fixture
def desk(tmp_path, weather):
    d = Desktop(tmp_path, env={"NDE_WEATHER_SERVER": weather.url, "XDG_DATA_DIRS": "/nonexistent",
                               "XDG_DATA_HOME": str(tmp_path / "share"), "VK_DRIVER_FILES": "/nonexistent"},
                screen=SCREEN)
    d.services = []
    yield d
    d.close()
    for s in d.services:
        s.close()


def clients(d):
    return d.prop(d.root, "_NET_CLIENT_LIST") or []


def place(d, window):
    """x, y, width and height without the frame."""
    w = d.dpy.create_resource_object("window", window)
    where, size = w.translate_coords(d.root, 0, 0), w.get_geometry()
    return -where.x, -where.y, size.width, size.height


def new_window(d, before):
    window = wait_for(lambda: next((i for i in clients(d) if i not in before), None), "a new window")
    wait_for(lambda: d.active() == window, "it has the keyboard")
    x, y, w, h = place(d, window)
    d.settled_pixels(x, y, min(w, SCREEN[0] - x), min(h, SCREEN[1] - y))
    return window


def check_fits(d, window):
    x, y, w, h = place(d, window)
    assert x >= 0 and y >= 0 and x + w <= SCREEN[0] and y + h <= SCREEN[1], f"{w}x{h} at {x}, {y}"


def test_windows_of_the_programs(desk):
    for name in ("NEXO_SETTINGS", "NEXO_FILES"):
        before = clients(desk)
        desk.program = desk.start([os.environ[name]])
        check_fits(desk, new_window(desk, before))
    before = clients(desk)
    desk.keys("Control_L", "comma")  # the preferences of the file manager
    check_fits(desk, new_window(desk, before))


def test_long_form_scrolls(desk):
    nm = NetworkManager(desk.env["DBUS_SYSTEM_BUS_ADDRESS"], points=(), saved=())
    desk.services.append(nm)
    desk.program = desk.start([os.environ["NEXO_SETTINGS"], "--page=network"])
    settings = new_window(desk, [])
    x, y, _, height = place(desk, settings)

    def form():
        return next((i for i in clients(desk) if i != settings), None)
    # The key for hidden networks is somewhere below the list.
    for at in range(120, height - 10, 20):
        desk.click(x + 268 + 40, y + at)
        desk.settled_pixels(x + 244, y, 300, min(height, SCREEN[1] - y))
        if form():
            break
    window = new_window(desk, [settings])
    check_fits(desk, window)
    x, y, w, h = place(desk, window)
    top = desk.root.get_image(x + 10, y + 10, w - 60, 150, 2, 0xFFFFFFFF).data
    desk.move(x + 60, y + 100)
    for _ in range(5):
        desk.click(x + 60, y + 100, 5)  # the wheel
    desk.settled_pixels(x, y, w, h)
    assert desk.root.get_image(x + 10, y + 10, w - 60, 150, 2, 0xFFFFFFFF).data != top, "it scrolls"
    # "Cancel" can still be seen: the first key in the lowest line, wherever its text puts it.
    for at in range(w // 2, w - 20, 20):
        desk.click(x + at, y + h - 20 - 18)
        desk.settled_pixels(x, y, w, h)
        if not form():
            break
    wait_for(lambda: not form(), "closed")


def test_weather_scrolls(desk):
    desk.start_settings()
    desk.setting("TaskbarFloats", ("b", False))
    desk.setting("WeatherPlace", ("s", "49.75;19.97;Pcim;powiat myślenicki"))
    desk.start_taskbar()

    def opened():
        for x in range(SCREEN[0] - 130, SCREEN[0] - 260, -6):
            desk.click(x, SCREEN[1] - BAR // 2)
            desk.settled_pixels(SCREEN[0] - 420, 0, 420, SCREEN[1])
            if any(m[2] == 380 for m in menus(desk)):
                return True
            desk.type_key("Escape")
        return False
    wait_for(opened, "the weather")
    x, y, w, h = still_menus(desk, 1)[0]
    assert y >= 0 and y + h <= SCREEN[1] - BAR, f"{w}x{h} at {x}, {y}"
    before = desk.root.get_image(x + 10, y + 10, w - 40, h - 80, 2, 0xFFFFFFFF).data
    for _ in range(3):
        desk.click(x + 100, y + 100, 5)
    desk.settled_pixels(x, y, w, h)
    assert desk.root.get_image(x + 10, y + 10, w - 40, h - 80, 2, 0xFFFFFFFF).data != before, "the days below"

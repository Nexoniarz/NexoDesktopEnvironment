# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""What the taskbar says at the bottom of the screen when something changes, and the sounds."""

import contextlib
import os
import time

import pytest
from conftest import SCREEN, wait_for
from system_services import ADAPTER, DEVICE, NM_PATH, STICK, WIFI, BlueZ, Disks, NetworkManager
from test_quick import HEADSET, desk, pactl, service, sound  # noqa: F401 (fixtures)
from Xlib import X, error
from Xlib.protocol import event

NM = "org.freedesktop.NetworkManager"
KEY = (24, SCREEN[1] - 30)  # Start


def shown(d):
    """The texts of the program's windows that can be seen: the pill has its text as its title."""
    out = []
    for number in d.prop(d.root, "_NET_CLIENT_LIST") or []:
        window = d.dpy.create_resource_object("window", number)
        with contextlib.suppress(error.XError):
            name = window.get_full_property(d.dpy.intern_atom("_NET_WM_NAME"), X.AnyPropertyType)
            if name and window.get_attributes().map_state == X.IsViewable:
                out.append(name.value.decode())
    return out


def says(d, text):
    wait_for(lambda: text in shown(d), f"“{text}”; there is {shown(d)}")


def is_quiet(d, seconds=1):
    """Nothing but the taskbar is shown meanwhile."""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        assert shown(d) == ["Taskbar"]
        time.sleep(0.05)


class Played:
    """Counts what the sound server starts to play."""

    def __init__(self, d):
        self.path = d.tmp_path / "events"
        self.d = d
        with open(self.path, "wb") as out:
            before, d.log = d.log, out
            d.start(["pactl", "subscribe"])
            d.log = before
        wait_for(lambda: len(pactl(d, "list", "samples", "short").splitlines()) == 5, "the sounds")

    def count(self):
        return self.path.read_text(encoding="utf-8").count("Event 'new' on sink-input")


@pytest.fixture
def heard(sound):  # noqa: F811
    sound.start_settings()
    sound.start_taskbar()
    return sound, Played(sound)


def test_level_that_another_program_changes(sound):  # noqa: F811
    pactl(sound, "set-sink-volume", "test", "50%")
    sound.start_taskbar()
    wait_for(lambda: len(pactl(sound, "list", "samples", "short").splitlines()) == 5, "a connection")
    is_quiet(sound)
    pactl(sound, "set-sink-volume", "test", "30%")
    says(sound, "Level")
    wait_for(lambda: shown(sound) == ["Taskbar"], "it goes by itself")
    pactl(sound, "set-sink-mute", "test", "1")
    says(sound, "Level")


def test_another_output(sound):  # noqa: F811
    sound.start_taskbar()
    pactl(sound, "load-module", "module-null-sink", "sink_name=other",
          "sink_properties=device.description=Headphones")
    is_quiet(sound)
    pactl(sound, "set-default-sink", "other")
    says(sound, "Sound: Headphones")


def test_wifi(desk):  # noqa: F811
    nm = service(desk, NetworkManager)
    desk.start_taskbar()
    is_quiet(desk)
    nm.connected(0)
    says(desk, "Connected to Home")
    nm.change(WIFI, f"{NM}.Device.Wireless", ActiveAccessPoint=("o", "/"))
    nm.change(WIFI, f"{NM}.Device", State=("u", 30))
    nm.change(NM_PATH, NM, PrimaryConnection=("o", "/"))
    says(desk, "Disconnected from Home")


def test_bluetooth(desk):  # noqa: F811
    bluez = service(desk, BlueZ)
    bluez.objects[ADAPTER]["org.bluez.Adapter1"]["Powered"] = ("b", True)
    desk.start_taskbar()
    is_quiet(desk)
    bluez.change(HEADSET, DEVICE, Connected=("b", True))
    says(desk, "Headset is connected")
    bluez.lose(HEADSET, "Local")
    says(desk, "Headset was disconnected")


def test_disks_wait_for_each_other(desk):  # noqa: F811
    disks = service(desk, Disks, {})
    stick = disks.objects[STICK]
    desk.start_taskbar()
    is_quiet(desk)
    disks.remove(STICK)
    says(desk, "STICK was disconnected")
    disks.add(STICK, stick)
    assert "STICK was disconnected" in shown(desk), "the first one has to be read"
    says(desk, "STICK is connected")
    disks.add(STICK + "9", Disks.block("PHOTOS"))
    says(desk, "PHOTOS is connected")


def test_clicks_make_a_sound(heard):
    d, played = heard
    d.click(*KEY)
    wait_for(lambda: played.count() == 1, "a click")


def test_buttons_of_windows_make_a_sound(heard):
    d, played = heard
    w = d.window()
    place = d.root.translate_coords(w, 0, 0)
    d.click(place.x + w.get_geometry().width - 17 - 30, place.y - 17)  # to maximize
    wait_for(lambda: played.count() == 1, "a click")


def test_sounds_can_be_switched_off(heard):
    d, played = heard
    d.setting("SoundClicks", ("b", False))
    d.click(*KEY)
    time.sleep(0.5)
    assert played.count() == 0
    pactl(d, "set-sink-volume", "test", "30%")
    wait_for(lambda: played.count() == 1, "the other sounds")
    d.setting("SoundEffects", ("b", False))
    pactl(d, "set-sink-volume", "test", "60%")
    time.sleep(0.5)
    assert played.count() == 1


def test_notifications_make_a_sound(heard):
    d, played = heard
    d.start_notify()
    d.notify()
    wait_for(lambda: played.count() == 1, "a sound")
    d.notify(hints={"suppress-sound": ("b", True)})
    time.sleep(0.5)
    assert played.count() == 1, "the program wants none"


def test_wrong_requests_are_ignored(heard):
    d, played = heard
    kind = d.dpy.intern_atom("_NEXO_SOUND")
    player = d.dpy.get_selection_owner(kind)
    for number in (5, 2**31 - 1, 2**32 - 1, *[0] * 50):
        player.send_event(event.ClientMessage(window=player, client_type=kind, data=(32, [number, 0, 0, 0, 0])))
    d.dpy.sync()
    time.sleep(0.5)
    assert 1 <= played.count() <= 3, "many at once are one"
    assert d.program.poll() is None


def middle_of(d, title):
    """Where the middle of the window with this title is, from the left."""
    for number in d.prop(d.root, "_NET_CLIENT_LIST") or []:
        window = d.dpy.create_resource_object("window", number)
        with contextlib.suppress(error.XError):
            name = window.get_full_property(d.dpy.intern_atom("_NET_WM_NAME"), X.AnyPropertyType)
            if name and name.value.decode() == title:
                width = window.get_geometry().width
                return window.translate_coords(d.root, 0, 0).x * -1 + width / 2, width
    return None


def test_messages_are_in_the_middle(sound):  # noqa: F811
    """Also a level after a text, which is wider."""
    sound.start_taskbar()
    text = "Sound: Headphones_with_quite_a_long_name"
    pactl(sound, "load-module", "module-null-sink", "sink_name=other",
          "sink_properties=device.description=" + text.removeprefix("Sound: "))
    is_quiet(sound)
    pactl(sound, "set-default-sink", "other")
    says(sound, text)
    pactl(sound, "set-sink-volume", "other", "30%")
    says(sound, "Level")
    wait_for(lambda: middle_of(sound, "Level") == (SCREEN[0] / 2, 300), "it is in the middle")


def test_changes_do_not_scroll_the_settings(sound):  # noqa: F811
    """The keyboard belongs to the first thing on the page, which is above what is seen."""
    d = sound
    d.start_settings()
    d.start_taskbar()
    d.start([os.environ["NEXO_SETTINGS"], "--page=appearance"])
    says(d, "Settings")
    left = int(middle_of(d, "Settings")[0])
    area = left - 180, 80, 500, 300

    def picture():
        d.settled_pixels(*area)
        return d.root.get_image(*area, X.ZPixmap, 0xFFFFFFFF).data
    top = picture()
    for _ in range(4):
        d.click(left + 100, 400, 5)
    wait_for(lambda: picture() != top, "it is scrolled")
    before = picture()
    pactl(d, "set-sink-volume", "test", "35%")
    says(d, "Level")
    time.sleep(0.3)
    assert picture() == before, "the volume"
    d.setting("SoundClicks", ("b", False))
    time.sleep(0.3)
    assert picture() == before, "a setting"
    for name, other, own in (("Theme", "dark", "light"), ("Style", "flat", "reliefui")):
        for value in (other, own):
            d.setting(name, ("s", value))
            time.sleep(0.4)
        assert picture() == before, f"{name}, there and back"

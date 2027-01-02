# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The quick settings: networks, Bluetooth, sound, brightness, night light."""

import shutil
import subprocess
import time

import pytest
from conftest import SCREEN, TIMEOUT, Desktop, wait_for
from jeepney import DBusAddress, new_method_return, new_signal
from system_services import (ADAPTER, DEVICE, EAP, NM_PATH, PSK, WIFI, BlueZ, NetworkManager, Service,
                             UPower, mouse)
from test_taskbar import MIDDLE, TOP, still_menus
from tray_programs import FakeLogin
from Xlib import X, XK
from Xlib.error import XError
from Xlib.ext import xtest

MARGIN = 8
LEFT, BOTTOM = SCREEN[0] - 360 - MARGIN, TOP - MARGIN
LIST_TOP = BOTTOM - 560
LEVEL = 116 + 6 + 20  # the middle of the first one, from the top of the panel; on a card
PROGRAMS = 116 + 6 + 40 + 6 + 8  # the next card
BLUE, VIOLET, AMBER, ROSE = "1d8cf0", "8b5cf6", "ffad1f", "ee2b7f"
WIDTH, HEIGHT, GAP = 160, 84, 8  # of the keys that are on or off


@pytest.fixture
def desk(tmp_path):
    (tmp_path / "nexo").mkdir()
    (tmp_path / "nexo/taskbar.conf").write_text("small=no\n", encoding="utf-8")
    d = Desktop(tmp_path, env={"XDG_DATA_HOME": str(tmp_path / "data"),
                               "XDG_DATA_DIRS": str(tmp_path / "none"),
                               "NDE_BACKLIGHT_DIR": str(tmp_path / "backlight"),
                               "NTK_RELIEF_THEME": "dark"})
    d.services = []
    yield d
    d.close()
    for s in d.services:
        s.close()


def service(d, cls, *args, **kwargs):
    s = cls(d.env["DBUS_SYSTEM_BUS_ADDRESS"], *args, **kwargs)
    d.services.append(s)
    return s


def is_open(d):
    """Its ground is another colour than the empty desktop's."""
    return d.pixels(SCREEN[0] - MARGIN - 4, BOTTOM - 24, 1, 1) != {"000000"}


def at_rest(d):
    return d.pixels(LEFT + 3, BOTTOM - 24, 1, 1) != {"000000"}


def open_panel(d):
    # The button is the first thing to the left of the clock.
    d.click(SCREEN[0] - 122, MIDDLE)
    wait_for(lambda: at_rest(d), "the panel")


def top(d):
    """The panel is as high as what is in it, and nothing is at its left edge."""
    return next(y for y in range(BOTTOM - 24, 0, -1) if d.pixels(LEFT + 4, y, 1, 1) == {"000000"}) + 1


def key(d, number):
    """The middle of the first line of a key."""
    return (LEFT + 16 + number % 2 * (WIDTH + GAP) + WIDTH // 2,
            top(d) + 116 + number // 2 * (HEIGHT + GAP) + 24)


def colour(d, number):
    x, y = key(d, number)
    return next(iter(d.pixels(x, y - 18, 1, 1)))


def row(number):
    return LEFT + 150, LIST_TOP + 64 + 6 + 26 + number * 56


def more(d, number):
    x, y = key(d, number)
    return x + WIDTH // 2 - 14, y


def test_opens_and_closes(desk):
    desk.start_taskbar()
    open_panel(desk)
    assert desk.pixels(LEFT + 100, TOP - 3, 1, 1) == {"000000"}, "a card with room around it"
    desk.click(200, 200)
    wait_for(lambda: not is_open(desk), "closed by a click beside it")
    desk.keys("Super_L", "a")
    wait_for(lambda: at_rest(desk), "opened by the key")
    desk.type_key("Escape")
    wait_for(lambda: not is_open(desk), "closed by Escape")


def test_night_light_and_do_not_disturb(desk):
    (desk.tmp_path / "nexo/settings.conf").write_text("taskbar-floats=no\n", encoding="utf-8")
    desk.start_settings()
    desk.start_taskbar()
    open_panel(desk)
    desk.settled_pixels(LEFT, 200, 340, 540)
    desk.click(*key(desk, 0))
    wait_for(lambda: colour(desk, 0) == AMBER, "night light on")
    assert desk.setting("NightLight") is True
    desk.setting("DoNotDisturb", ("b", True))  # as the settings program would
    wait_for(lambda: colour(desk, 1) == ROSE, "the change from elsewhere")
    desk.click(*key(desk, 1))
    wait_for(lambda: desk.setting("DoNotDisturb") is False, "off again")


def test_wifi_on_and_off(desk):
    nm = service(desk, NetworkManager)
    desk.start_taskbar()
    open_panel(desk)
    wait_for(lambda: colour(desk, 0) == BLUE, "Wi-Fi on")
    desk.click(*key(desk, 0))
    wait_for(lambda: nm.objects[NM_PATH]["org.freedesktop.NetworkManager"]["WirelessEnabled"][1]
             is False, "Wi-Fi off")
    wait_for(lambda: colour(desk, 0) != BLUE, "the key off")


def test_join_networks(desk):
    nm = service(desk, NetworkManager)
    desk.start_taskbar()
    open_panel(desk)
    wait_for(lambda: colour(desk, 0) == BLUE, "Wi-Fi on")
    wait_for(lambda: nm.called("GetSettings"), "what is saved")
    desk.click(*more(desk, 0))
    wait_for(lambda: nm.called("RequestScan"), "a look for networks")
    desk.click(*row(0))  # Home, as it is saved
    wait_for(lambda: nm.called("ActivateConnection"), "joining")
    assert nm.called("ActivateConnection")[0][1] == (NM_PATH + "/Settings/0", WIFI, nm.point(0))
    nm.connected(0)
    desk.click(*row(1))  # Cafe is open
    wait_for(lambda: nm.called("AddAndActivateConnection"), "joining")
    assert nm.called("AddAndActivateConnection")[0][1] == ({}, WIFI, nm.point(1))
    nm.connected(1)
    wait_for(lambda: desk.settled_pixels(LEFT, LIST_TOP + 64, 340, 200), "the list at rest")
    desk.click(*row(0))
    wait_for(lambda: nm.called("Disconnect"), "leaving the one in use, now the first")


def test_password(desk):
    nm = service(desk, NetworkManager, points=(("New", 90, PSK),), saved=())
    desk.start_taskbar()
    open_panel(desk)
    wait_for(lambda: colour(desk, 0) == BLUE, "Wi-Fi on")
    desk.click(*more(desk, 0))
    wait_for(lambda: nm.called("RequestScan"), "the list")
    desk.click(*row(0))
    desk.settled_pixels(LEFT, LIST_TOP + 64, 340, 200)
    desk.type("short")
    desk.type_key("Return")
    desk.type("butlonger")
    nm.change(nm.point(0), "org.freedesktop.NetworkManager.AccessPoint", Strength=("y", 20))
    desk.settled_pixels(LEFT, LIST_TOP + 64, 340, 200)
    desk.type("still")  # a change doesn't take away what was typed
    desk.type_key("Return")
    wait_for(lambda: nm.called("AddAndActivateConnection"), "joining")
    settings, device, point = nm.called("AddAndActivateConnection")[0][1]
    assert settings == {"802-11-wireless-security": {"key-mgmt": ("s", "wpa-psk"),
                                                     "psk": ("s", "shortbutlongerstill")}}
    assert (device, point) == (WIFI, nm.point(0))
    nm.failed()
    wait_for(lambda: nm.called("Delete") == [(NM_PATH + "/Settings/9", ())],
             "the connection with the wrong password forgotten")
    assert "shortbutlonger" not in desk.output(), "passwords don't belong into logs"


def test_hostile_networks(desk):
    points = [(b"\xff\xfe\n@&%s" + bytes([65 + i % 26, 65 + i // 26]), 255 - i % 256, PSK)
              for i in range(300)]
    nm = service(desk, NetworkManager, points=points, saved=())
    nm.objects[WIFI]["org.freedesktop.NetworkManager.Device.Wireless"]["AccessPoints"][1].append("/none")
    desk.start_taskbar()
    open_panel(desk)
    wait_for(lambda: colour(desk, 0) == BLUE, "Wi-Fi on")
    desk.click(*more(desk, 0))
    wait_for(lambda: nm.called("RequestScan"), "the list")
    for change in ({"WirelessEnabled": ("s", "x")}, {"PrimaryConnection": ("i", 5)},
                   {"WirelessEnabled": ("b", True)}):
        nm.change(NM_PATH, "org.freedesktop.NetworkManager", **change)
    nm.close()
    desk.services.remove(nm)
    desk.type_key("Escape")
    wait_for(lambda: at_rest(desk) and colour(desk, 0) != BLUE, "no Wi-Fi without the service")


def test_bluetooth(desk):
    bluez = service(desk, BlueZ)
    desk.start_taskbar()
    open_panel(desk)
    desk.settled_pixels(LEFT, 200, 340, 540)
    desk.click(*key(desk, 0))
    wait_for(lambda: colour(desk, 0) == VIOLET, "Bluetooth on")
    desk.click(*more(desk, 0))
    desk.settled_pixels(LEFT, 200, 340, 540)
    desk.click(*row(1))  # nothing is there: the other device isn't paired
    desk.click(*row(0))
    wait_for(lambda: bluez.called("Connect"), "the headset")
    assert bluez.called("Connect") == [(ADAPTER + "/dev_1", ())]


HEADSET = ADAPTER + "/dev_1"


def test_connect_looks_for_the_device(desk):
    bluez = service(desk, BlueZ)
    bluez.objects[ADAPTER]["org.bluez.Adapter1"]["Powered"] = ("b", True)
    bluez.away.add(HEADSET)
    desk.start_taskbar()
    open_panel(desk)
    desk.settled_pixels(LEFT, 200, 340, 540)
    desk.click(*more(desk, 0))
    desk.settled_pixels(LEFT, 200, 340, 540)
    desk.click(*row(0))
    wait_for(lambda: bluez.called("StartDiscovery"), "a search for it")
    assert bluez.objects[HEADSET][DEVICE]["Trusted"] == ("b", True), "it may come back by itself"
    bluez.come(HEADSET)
    wait_for(lambda: bluez.objects[HEADSET][DEVICE]["Connected"][1], "connected once it was heard")
    wait_for(lambda: bluez.called("StopDiscovery"), "the search is over")
    assert len(bluez.called("Connect")) == 2


def lost_headset(desk, reason, away=False, battery=70):
    said = Service(desk.env["DBUS_SESSION_BUS_ADDRESS"], "org.freedesktop.Notifications", {})
    desk.services.append(said)
    bluez = service(desk, BlueZ)
    bluez.objects[ADAPTER]["org.bluez.Adapter1"]["Powered"] = ("b", True)
    bluez.objects[HEADSET][DEVICE]["Connected"] = ("b", True)
    bluez.objects[HEADSET]["org.bluez.Battery1"]["Percentage"] = ("y", battery)
    desk.start_taskbar()
    open_panel(desk)  # it has read the devices then
    desk.settled_pixels(LEFT, 200, 340, 540)
    if away:
        bluez.away.add(HEADSET)
    bluez.lose(HEADSET, reason)
    return bluez, said


def test_brings_back_a_lost_device(desk):
    bluez, said = lost_headset(desk, "Timeout", away=True)
    wait_for(lambda: bluez.called("StartDiscovery"), "a search for it")
    bluez.come(HEADSET, -90)
    wait_for(lambda: said.called("Notify"), "a notification")
    body = said.called("Notify")[0][1]
    assert body[3] == "Headset is connected again" and "weak" in body[4], body
    assert bluez.objects[HEADSET][DEVICE]["Connected"][1]
    assert "Trusted" not in bluez.objects[HEADSET][DEVICE], "that is for the user to say"


def test_leaves_a_device_that_was_disconnected(desk):
    bluez, said = lost_headset(desk, "Local")
    time.sleep(3)  # longer than it waits before it would try
    assert not bluez.called("Connect") and not said.called("Notify")


def test_tells_of_an_empty_device(desk):
    bluez, said = lost_headset(desk, "Remote", battery=4)
    wait_for(lambda: said.called("Notify"), "a notification")
    body = said.called("Notify")[0][1]
    assert body[3] == "Headset was disconnected" and "4%" in body[4], body
    assert not bluez.called("Connect")


def test_brightness(desk):
    screen = desk.tmp_path / "backlight/panel0"
    screen.mkdir(parents=True)
    (screen / "max_brightness").write_text("400\n", encoding="ascii")
    (screen / "brightness").write_text("100\n", encoding="ascii")
    login = service(desk, Service, "org.freedesktop.login1", {})
    desk.start_taskbar()
    open_panel(desk)
    desk.click(LEFT + 16 + 48 + 110, top(desk) + 116 + GAP + 20)  # about the middle of the line
    wait_for(lambda: login.called("SetBrightness"), "a new brightness")
    path, (subsystem, name, value) = login.called("SetBrightness")[-1]
    assert (path, subsystem, name) == ("/org/freedesktop/login1/session/auto", "backlight", "panel0")
    assert 150 < value < 250


@pytest.fixture
def sound(desk):
    program = shutil.which("pulseaudio")
    if not program:
        pytest.skip("pulseaudio is needed to test the sound")

    def start():
        desk.pulse = desk.start([
            program, "-n", "--daemonize=no", "--exit-idle-time=-1", "--use-pid-file=no",
            "--disable-shm=yes", "--load=module-null-sink sink_name=test",
            f"--load=module-native-protocol-unix auth-anonymous=1 socket={desk.sockets}/pulse-socket"])
        wait_for((desk.sockets / "pulse-socket").exists, "the sound server")
    desk.start_pulse = start
    start()
    return desk


def pactl(d, *command):
    return subprocess.run(["pactl", *command], env=d.env, check=True, capture_output=True,
                          text=True, timeout=TIMEOUT).stdout


def test_sound(sound):
    pactl(sound, "set-sink-volume", "test", "50%", "25%")
    sound.start_taskbar()
    open_panel(sound)
    sound.settled_pixels(LEFT, 200, 340, 540)
    line = top(sound) + LEVEL
    sound.click(LEFT + 16 + 20, line)
    wait_for(lambda: "yes" in pactl(sound, "get-sink-mute", "test"), "silence")
    sound.click(LEFT + 16 + 48 + 214, line)  # near the end
    wait_for(lambda: "no" in pactl(sound, "get-sink-mute", "test"), "sound again")

    def volumes():
        return [int(w[:-1]) for w in pactl(sound, "get-sink-volume", "test").split()
                if w.endswith("%")]
    left, right = wait_for(lambda: volumes() if volumes()[0] > 85 else None, "louder")
    assert abs(left - 2 * right) <= 2, "the balance has to stay"
    sound.type_key("Escape")
    wait_for(lambda: not is_open(sound), "closed")
    for _ in range(4):
        sound.click(SCREEN[0] - 122, MIDDLE, number=5)
    wait_for(lambda: volumes()[0] <= left - 19, "quieter by the wheel")


def test_sound_of_programs(sound):
    """Each one that plays has a level of its own, below that of all."""
    pactl(sound, "set-sink-volume", "test", "50%")
    sound.start(["pacat", "--playback", "--raw", "--client-name=Player", "--stream-name=A song", "/dev/zero"])
    wait_for(lambda: pactl(sound, "list", "sink-inputs", "short"), "it plays")
    sound.start_taskbar()
    open_panel(sound)
    sound.settled_pixels(LEFT, 200, 340, 540)
    folded = top(sound)
    assert folded > SCREEN[1] - 48 - 420, "not as high as with the levels"
    sound.click(LEFT + 100, folded + PROGRAMS + 6 + 18)
    wait_for(lambda: top(sound) < folded, "unfolded")
    sound.settled_pixels(LEFT, 200, 340, 540)
    line = top(sound) + PROGRAMS + 6 + 36 + 4 + 20 + 12

    def state():
        return pactl(sound, "list", "sink-inputs")
    sound.click(LEFT + 16 + 20, line)
    wait_for(lambda: "Mute: yes" in state(), "silence")
    sound.settled_pixels(LEFT, 200, 340, 540)
    sound.click(LEFT + 202, line)  # in the middle
    wait_for(lambda: any(f" {i}%" in state() for i in range(40, 62)), "quieter")
    assert "50%" in pactl(sound, "get-sink-volume", "test"), "the others stay as they were"


def test_choose_where_it_plays(sound):
    pactl(sound, "load-module", "module-null-sink", "sink_name=other", "sink_properties=device.description=Other")
    pactl(sound, "set-default-sink", "test")
    sound.start_taskbar()
    open_panel(sound)
    sound.settled_pixels(LEFT, 200, 340, 540)
    sound.click(LEFT + 150, top(sound) + LEVEL + 20 + 18)
    x, y, w, h = still_menus(sound, 2)[1]
    sound.click(x + w // 2, y + h * 3 // 4)
    wait_for(lambda: pactl(sound, "get-default-sink").strip() == "other", "the other one")


def test_sound_server_comes_back(sound):
    sound.start_taskbar()
    sound.pulse.terminate()
    sound.pulse.wait(TIMEOUT)
    sound.start_pulse()
    open_panel(sound)
    wait_for(lambda: len(sound.pixels(LEFT + 70, top(sound) + 116 + GAP + 16, 200, 8)) > 1, "its slider", timeout=8)


def test_power(desk):
    login = FakeLogin(desk.env["DBUS_SYSTEM_BUS_ADDRESS"])
    desk.start_taskbar()
    open_panel(desk)
    desk.click(SCREEN[0] - MARGIN - 16 - 20, BOTTOM - 16 - 20)
    x, y, w, h = still_menus(desk, 2)[1]  # the panel is the first
    desk.click(x + w // 2, y + h // 6)  # sleep, restart, shut down
    wait_for(lambda: login.asked() == ["Suspend"], "sleep")


def test_lock(desk):
    FakeLogin(desk.env["DBUS_SYSTEM_BUS_ADDRESS"])
    folder = desk.tmp_path / "bin"
    folder.mkdir()
    program = folder / "nexo-lock"
    program.write_text(f'#!/bin/sh\ntouch "{desk.tmp_path}/locked"\n', encoding="utf-8")
    program.chmod(0o755)
    desk.env["PATH"] = f"{folder}:{desk.env['PATH']}"
    desk.start_taskbar()
    open_panel(desk)
    desk.click(SCREEN[0] - MARGIN - 16 - 20, BOTTOM - 16 - 20)
    x, y, w, h = still_menus(desk, 2)[1]
    desk.click(x + w // 2, y + h // 8)  # lock, sleep, restart, shut down
    wait_for(lambda: (desk.tmp_path / "locked").exists(), "locked")


def test_settings_program(desk):
    """The panel tells it which page is wanted."""
    said = desk.tmp_path / "said"
    program = desk.tmp_path / "settings.sh"
    program.write_text(f'#!/bin/sh\necho "page:$*" >> "{said}"\n', encoding="utf-8")
    program.chmod(0o755)
    folder = desk.tmp_path / "data/applications"
    folder.mkdir(parents=True)
    (folder / "org.nexodesktop.Settings.desktop").write_text(
        f"[Desktop Entry]\nType=Application\nName=Settings\nExec={program}\n", encoding="utf-8")
    nm = service(desk, NetworkManager, points=(("Office", 40, EAP),), saved=())
    desk.start_taskbar()
    open_panel(desk)
    wait_for(lambda: colour(desk, 0) == BLUE, "Wi-Fi on")
    desk.click(LEFT + 60, BOTTOM - 16 - 20)  # all settings
    wait_for(lambda: said.exists() and said.read_text(encoding="utf-8") == "page:\n", "the program")
    wait_for(lambda: not is_open(desk), "the panel out of the way")
    open_panel(desk)
    desk.click(*more(desk, 0))
    wait_for(lambda: nm.called("RequestScan"), "the list")
    desk.click(*row(0))  # wants a user name as well
    wait_for(lambda: said.read_text(encoding="utf-8").endswith("page:--page=network\n"), "its page")


def test_volume_keys(sound):
    pactl(sound, "set-sink-volume", "test", "50%")
    sound.start_taskbar()
    centre = SCREEN[0] // 2 - 100, TOP - 24 - 26, 8, 1

    def volume():
        return pactl(sound, "get-sink-volume", "test").split("%")[0].split()[-1]
    # The taskbar may not know the sound server yet.
    wait_for(lambda: sound.type_key("XF86_AudioRaiseVolume") or volume() != "50", "louder")
    wait_for(lambda: sound.pixels(*centre) != {"000000"}, "the picture of it")
    wait_for(lambda: sound.pixels(*centre) == {"000000"}, "that goes away")
    sound.type_key("XF86_AudioMute")
    wait_for(lambda: "yes" in pactl(sound, "get-sink-mute", "test"), "silence")
    before = int(volume())
    sound.type_key("XF86_AudioLowerVolume")
    wait_for(lambda: int(volume()) == before - 5, "quieter")
    wait_for(lambda: "no" in pactl(sound, "get-sink-mute", "test"), "and audible")


class Player(Service):
    def __init__(self, address, name, status):
        self.status = status
        super().__init__(address, f"org.mpris.MediaPlayer2.{name}", {})

    def answer(self, message, name, path):
        about = {"PlaybackStatus": ("s", self.status)} if message.body == ("org.mpris.MediaPlayer2.Player",) else {}
        return new_method_return(message, "a{sv}", (about,)) if name == "GetAll" else new_method_return(message)


def test_player_keys(desk):
    """The one that plays gets them, not the first."""
    quiet, playing = service(desk, Player, "a", "Paused"), service(desk, Player, "b", "Playing")
    desk.start_taskbar()
    desk.type_key("XF86_AudioNext")
    wait_for(lambda: playing.called("Next"), "the next song")
    desk.type_key("XF86_AudioPlay")
    wait_for(lambda: playing.called("PlayPause"), "a pause")
    assert not quiet.called("Next") and not quiet.called("PlayPause")


def test_button_of_headphones(desk):
    """One button that sends "play" or "pause", each by a key of its own: one press is enough."""
    players = service(desk, Player, "a", "Paused"), service(desk, Player, "b", "Playing")
    codes = {}
    for name in ("XF86_AudioPlay", "XF86_AudioPause"):
        symbol = XK.string_to_keysym(name)
        codes[name] = [code for code, index in desk.dpy.keysym_to_keycodes(symbol) if index == 0]
    assert len(codes["XF86_AudioPlay"]) > 1 and codes["XF86_AudioPause"], codes
    desk.start_taskbar()
    count = 0
    for code in codes["XF86_AudioPause"] + codes["XF86_AudioPlay"]:
        for kind in (X.KeyPress, X.KeyRelease):
            xtest.fake_input(desk.dpy, kind, code)
        desk.dpy.sync()
        count += 1
        wait_for(lambda n=count: len(players[1].called("PlayPause")) == n, f"key {code}")
        players[1].status = "Paused" if players[1].status == "Playing" else "Playing"
    assert not players[0].called("PlayPause"), "the one that was paused before stays so"


def test_battery_of_the_mouse(desk):
    desk.start_taskbar()
    desk.settled_pixels(SCREEN[0] - 190, TOP + 4, 40, 40)
    before = desk.pixels(SCREEN[0] - 190, TOP + 4, 40, 40)
    power = service(desk, UPower, {"line": {"Type": ("u", 1)}, "mouse": mouse(82.4),
                                   "broken": {"Type": ("s", "x"), "Percentage": ("d", float("nan"))}})
    wait_for(lambda: desk.pixels(SCREEN[0] - 190, TOP + 4, 40, 40) != before, "its percentage on the bar")
    open_panel(desk)
    line = BOTTOM - 16 - 40 - 8 - 16  # above the footer
    desk.settled_pixels(LEFT, 200, 340, 540)
    assert len(desk.pixels(LEFT + 70, line - 10, 80, 20)) > 1, "its name in the panel"
    height = top(desk)
    power.bus.send(new_signal(DBusAddress(UPower.PATH, interface="org.freedesktop.UPower"), "DeviceRemoved",
                              "o", (power.path("mouse"),)))
    wait_for(lambda: top(desk) == height + 40, "one line less when it is gone")


def test_microphone_in_use(sound):
    """A red sign while a program listens; muting works from the panel."""
    pactl(sound, "load-module", "module-null-source", "source_name=mic")
    pactl(sound, "set-default-source", "mic")
    sound.start_taskbar()

    def reddish():
        return any(int(c[:2], 16) > 170 and int(c[2:4], 16) < 90 and int(c[4:], 16) < 110
                   for c in sound.pixels(SCREEN[0] - 220, TOP + 4, 110, 40))
    time.sleep(0.5)
    assert not reddish(), "nobody listens yet"
    recorder = sound.start(["parec", "--device=mic", "/dev/null"])
    wait_for(reddish, "the sign")
    recorder.terminate()
    recorder.wait(TIMEOUT)
    wait_for(lambda: not reddish(), "no sign any more")
    open_panel(sound)
    line = top(sound) + 116 + GAP + 20 + 48
    sound.settled_pixels(LEFT, 200, 340, 540)
    sound.click(LEFT + 16 + 20, line)
    wait_for(lambda: "yes" in pactl(sound, "get-source-mute", "mic"), "silence")


def test_camera_in_use(tmp_path):
    folder = tmp_path / "devices"
    folder.mkdir()
    (folder / "video0").touch()
    d = Desktop(tmp_path, env={"XDG_DATA_DIRS": str(tmp_path / "none"), "NDE_CAMERA_DIR": str(folder),
                               "NTK_RELIEF_THEME": "dark"})
    try:
        d.start_taskbar()

        def look():
            return d.pixels(SCREEN[0] - 200, TOP + 4, 90, 40)
        d.settled_pixels(SCREEN[0] - 200, TOP + 4, 90, 40)
        before = look()
        with open(folder / "video0", encoding="ascii"):
            wait_for(lambda: look() != before, "the sign")
        wait_for(lambda: look() == before, "no sign any more")
    finally:
        d.close()


def test_bluetooth_beside_the_clock(desk):
    """Only while it is on; without anything else it takes the place of the general sign."""
    bluez = service(desk, BlueZ)
    desk.start_taskbar()

    def sign():
        desk.click(300, 300)  # closes the panel, and the pointer is away from the button
        area = (SCREEN[0] - 140, TOP + 8, 36, 32)
        desk.settled_pixels(*area)
        return desk.root.get_image(*area, X.ZPixmap, 0xffffffff).data
    before = sign()
    assert sign() == before, "it stays while nothing happens"
    open_panel(desk)
    desk.click(*key(desk, 0))
    wait_for(lambda: bluez.objects[ADAPTER]["org.bluez.Adapter1"]["Powered"][1] is True, "on")
    wait_for(lambda: sign() != before, "the sign")


def test_warns_once_about_an_empty_battery(desk):
    said = Service(desk.env["DBUS_SESSION_BUS_ADDRESS"], "org.freedesktop.Notifications", {})
    desk.services.append(said)
    power = service(desk, UPower, devices={"mouse": mouse(4, WarningLevel=("u", 3)), "other": mouse(80)})
    desk.start_taskbar()
    wait_for(lambda: said.called("Notify"), "the warning")

    def percent(value, **more):
        power.bus.send(new_signal(
            DBusAddress(power.path("mouse"), interface="org.freedesktop.DBus.Properties"), "PropertiesChanged",
            "sa{sv}as", ("org.freedesktop.UPower.Device", {"Percentage": ("d", value), **more}, [])))
    percent(3.0)
    percent(50.0, State=("u", 1), WarningLevel=("u", 1))
    percent(4.0, State=("u", 2), WarningLevel=("u", 3))
    wait_for(lambda: len(said.called("Notify")) == 2, "again after it was charged")
    body = said.called("Notify")[0][1]
    assert "Test Mouse" in body[3] and "4%" in body[4] and body[6]["urgency"] == ("y", 2)


def test_click_beside_the_panel_counts(desk):
    """On the bar one click closes the panel and presses the button, not only the first."""
    service(desk, BlueZ)
    desk.start_taskbar()

    def covers(window):
        try:
            g = window.get_geometry()
            return (g.width, g.height) == SCREEN[:2] and window.get_attributes().map_state == X.IsViewable
        except XError:
            return False  # it went away meanwhile

    def start_is_open():
        return any(covers(w) for w in desk.root.query_tree().children)
    base = start_is_open()
    open_panel(desk)
    desk.click(24, MIDDLE)
    wait_for(lambda: start_is_open() and not base, "the start screen after one click")
    desk.type_key("Escape")
    wait_for(lambda: not start_is_open(), "closed")
    open_panel(desk)
    desk.click(SCREEN[0] - 122, MIDDLE)  # its own button only closes it
    desk.settled_pixels(LEFT, 200, 340, 540)
    assert len(desk.pixels(LEFT + 20, 760 - 200, 100, 20)) == 1, "the panel is closed"

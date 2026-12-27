# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
"""The settings program, with the fake services from the tests of NDE."""

import os
import shutil
import subprocess
import sys

import pytest

sys.path.insert(0, os.environ["NDE_TESTS"])

from conftest import SCREEN, TIMEOUT, Desktop, wait_for  # noqa: E402
from system_services import ADAPTER, NM, NM_PATH, PSK, BlueZ, NetworkManager  # noqa: E402

LEFT, TOP = 244 + 24, 24 + 52  # of a page's parts, in the window
LIST = TOP + 34 + 48  # the lists, below a line of text and a switch


@pytest.fixture
def desk(tmp_path):
    d = Desktop(tmp_path, env={"XDG_DATA_HOME": str(tmp_path / "data"),
                               "XDG_DATA_DIRS": str(tmp_path / "none"),
                               "NTK_RELIEF_THEME": "dark"})
    d.services = []
    yield d
    d.close()
    for s in d.services:
        s.close()


def service(d, cls, **kwargs):
    s = cls(d.env["DBUS_SYSTEM_BUS_ADDRESS"], **kwargs)
    d.services.append(s)
    return s


def open_page(d, page):
    d.program = d.start([os.environ["NEXO_SETTINGS"], f"--page={page}"])
    window = wait_for(lambda: d.prop(d.root, "_NET_CLIENT_LIST"), "the window")[0]
    wait_for(lambda: d.active() == window, "it has the keyboard")
    d.window = d.dpy.create_resource_object("window", window)
    rest(d)


def corner(d):
    where = d.window.translate_coords(d.root, 0, 0)
    return -where.x, -where.y


def rest(d):
    x, y = corner(d)
    d.settled_pixels(x + 244, y, 600, 640)


def click(d, x, y):
    left, top = corner(d)
    d.click(left + x, top + y)


def test_night_light(desk):
    desk.start_settings()
    open_page(desk, "night-light")
    click(desk, LEFT + 20, TOP + 34 + 18)
    wait_for(lambda: desk.setting("NightLight") is True, "on")
    line = TOP + 34 + 48 + 26 + 14
    click(desk, LEFT + 440, line)
    warm = wait_for(lambda: desk.setting("NightLightTemperature") < 3000
                    and desk.setting("NightLightTemperature"), "warmer to the right")
    assert warm % 100 == 0
    rest(desk)
    click(desk, LEFT + 40, line)
    wait_for(lambda: desk.setting("NightLightTemperature") > 5500, "cooler to the left")


def test_follows_the_panel(desk):
    desk.start_settings()
    open_page(desk, "notifications")
    x, y = corner(desk)
    before = desk.pixels(x + LEFT, y + TOP, 50, 36)
    desk.setting("DoNotDisturb", ("b", True))  # as the quick settings do
    wait_for(lambda: desk.pixels(x + LEFT, y + TOP, 50, 36) != before, "the switch moves")
    rest(desk)
    click(desk, LEFT + 20, TOP + 18)
    wait_for(lambda: desk.setting("DoNotDisturb") is False, "off")


def test_background(desk):
    desk.start_settings()
    open_page(desk, "background")
    patterns = TOP + 225 + 12 + 28
    click(desk, LEFT + 2 * 112 + 50, patterns + 30)
    wait_for(lambda: desk.setting("WallpaperPattern") == "ribbons", "the third pattern")
    rest(desk)
    click(desk, LEFT + 2 * 56 + 20, patterns + 152 + 8 + 28 + 20)
    wait_for(lambda: desk.setting("WallpaperColour") == "green", "the third colour")
    desk.setting("Wallpaper", ("s", "/nonexistent/picture.png"))
    wait_for(lambda: "cannot read the picture" in desk.output(), "the preview")
    rest(desk)
    click(desk, LEFT + room(desk) // 2, TOP + 225 + 12 + 18)
    wait_for(lambda: desk.setting("WallpaperFit") == "center", "the third fit")
    rest(desk)
    click(desk, LEFT + 372 + 90, TOP + 48 + 18)
    wait_for(lambda: desk.setting("Wallpaper") == "", "without the picture")


def room(d):
    return d.window.get_geometry().width - 244 - 48 - 16


def test_wifi_with_a_password(desk):
    nm = service(desk, NetworkManager, points=(("New", 90, PSK),), saved=())
    open_page(desk, "network")
    wait_for(lambda: nm.called("RequestScan"), "a look for networks")
    rest(desk)
    click(desk, LEFT + 150, LIST + 26)
    rest(desk)
    desk.type("longenough")
    desk.type_key("Return")
    wait_for(lambda: nm.called("AddAndActivateConnection"), "joining")
    settings = nm.called("AddAndActivateConnection")[0][1][0]
    assert settings["802-11-wireless-security"]["psk"] == ("s", "longenough")
    assert "longenough" not in desk.output(), "passwords don't belong into logs"
    rest(desk)
    click(desk, LEFT + 20, TOP + 34 + 18)
    wait_for(lambda: nm.objects[NM_PATH][NM]["WirelessEnabled"][1] is False, "Wi-Fi off")


def test_bluetooth(desk):
    bluez = service(desk, BlueZ)
    open_page(desk, "bluetooth")
    click(desk, LEFT + 20, TOP + 18)
    wait_for(lambda: bluez.objects[ADAPTER]["org.bluez.Adapter1"]["Powered"][1] is True, "on")
    rest(desk)
    click(desk, LEFT + 150, TOP + 48 + 26)
    wait_for(lambda: bluez.called("Connect") == [(ADAPTER + "/dev_1", ())], "the headset")


def test_sound(desk):
    program, pactl = shutil.which("pulseaudio"), shutil.which("pactl")
    if not program or not pactl:
        pytest.skip("pulseaudio is needed to test the sound")
    desk.start([program, "-n", "--daemonize=no", "--exit-idle-time=-1", "--use-pid-file=no",
                "--disable-shm=yes", "--load=module-null-sink sink_name=test",
                "--load=module-native-protocol-unix auth-anonymous=1 "
                f"socket={desk.tmp_path}/pulse-socket"])
    wait_for((desk.tmp_path / "pulse-socket").exists, "the sound server")

    def ask(what):
        return subprocess.run([pactl, what, "test"], env=desk.env, check=True, text=True,
                              capture_output=True, timeout=TIMEOUT).stdout

    open_page(desk, "sound")
    click(desk, LEFT + 60, TOP + 26 + 14)
    wait_for(lambda: int(ask("get-sink-volume").split("%")[0].split()[-1]) < 25, "quieter")
    rest(desk)
    click(desk, LEFT + 20, TOP + 26 + 40 + 18)
    wait_for(lambda: "yes" in ask("get-sink-mute"), "silence")


def test_all_pages_without_any_service(desk):
    """Every page says what is missing; sizes and closing work."""
    open_page(desk, "nonsense")  # the first page
    for i in range(8):
        click(desk, 100, 12 + 8 + 20 + i * 40)
        rest(desk)
    for width, height in ((700, 420), (SCREEN[0], SCREEN[1])):
        desk.window.configure(width=width, height=height)
        desk.dpy.sync()
        rest(desk)
    desk.program.terminate()
    assert desk.program.wait(TIMEOUT) == 0


def test_options():
    def run(*args):
        return subprocess.run([os.environ["NEXO_SETTINGS"], *args], capture_output=True, text=True,
                              timeout=TIMEOUT, check=False, env={**os.environ, "DISPLAY": ""})
    assert run("--version").stdout.startswith("nexo-settings ")
    assert "--page" in run("--help").stdout
    assert run("--wrong").returncode == 2


def test_appearance(desk):
    """The choices change the whole desktop, the title bars included."""
    desk.start_settings()
    open_page(desk, "appearance")
    themes = TOP + 26
    look = desk.dpy.intern_atom("_NEXO_THEME")

    def shared():
        return desk.window.query_tree().root.get_full_property(look, 0).value.decode()
    wait_for(lambda: shared() == "light blue round", "what is there at first")
    width = min((room(desk) - 24) // 3, 190)
    click(desk, LEFT + 2 * (width + 12) + 40, themes + 30)
    wait_for(lambda: shared() == "oled blue round", "the black theme")
    accents = themes + width * 5 // 8 + 22 + 24 + 26
    click(desk, LEFT + 4 * 56 + 20, accents + 20)
    wait_for(lambda: shared() == "oled violet round", "another accent")
    click(desk, LEFT + 40, accents + 44 + 24 + 26 + 18)
    wait_for(lambda: shared() == "oled violet square", "other corners")
    click(desk, LEFT + 20, accents + 44 + 24 + 26 + 36 + 24 + 18)
    wait_for(lambda: desk.setting("TaskbarFloats") is False, "the taskbar at the edge")

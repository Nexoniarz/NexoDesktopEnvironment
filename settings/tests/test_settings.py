# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The settings program, with the fake services from the tests of NDE."""

import io
import json
import os
import shutil
import struct
import subprocess
import sys
import tarfile
import time
from pathlib import Path

import pytest
from Xlib import X, Xatom

sys.path.insert(0, os.environ["NDE_TESTS"])

from conftest import SCREEN, TIMEOUT, Desktop, colour_profile, png, wait_for  # noqa: E402
from system_services import (ADAPTER, CABLE, DEVICE, EAP, NM, NM_PATH, PSK, WIFI, BlueZ, NetworkManager,  # noqa: E402
                             UPower, mouse)
from web_server import Server  # noqa: E402

LEFT, TOP = 244 + 24, 24 + 52  # of a page's parts, in the window
TEXT = 39  # a line of text and the gap below it
VPN = 26 + 48  # its heading and key, without a list
STYLES = TOP + 60 + 26 + 118 + 22 + 24 + 26 + 44 + 24 + 26 + 36 + 24 + 26  # the keys to add and remove them
LIST = TOP + TEXT + 48  # the lists, below a line of text and a switch


@pytest.fixture
def desk(tmp_path):
    d = Desktop(tmp_path, env={"XDG_DATA_HOME": str(tmp_path / "data"),
                               "XDG_DATA_DIRS": str(tmp_path / "none"),
                               "VK_DRIVER_FILES": "/nonexistent",  # not the real cards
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
    width, height = size(d)  # some tests change it
    d.settled_pixels(x + 244, y, min(600, width - x - 244), min(640, height - y))


def click(d, x, y):
    left, top = corner(d)
    d.click(left + x, top + y)


def click_field(d, x, y):
    """Letters could otherwise overtake the click, which goes through the window manager."""
    click(d, x, y)
    rest(d)


def test_night_light(desk):
    desk.start_settings()
    open_page(desk, "night-light")
    click(desk, LEFT + 20, TOP + TEXT + 18)
    wait_for(lambda: desk.setting("NightLight") is True, "on")
    line = TOP + TEXT + 48 + 26 + 14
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
    click(desk, LEFT + 270, TOP + 225 + 12 + 18)  # the patterns, beside the gallery
    rest(desk)
    patterns = TOP + 225 + 12 + 60 + 28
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
    click(desk, LEFT + 20, TOP + TEXT + 18)
    wait_for(lambda: nm.objects[NM_PATH][NM]["WirelessEnabled"][1] is False, "Wi-Fi off")


def dialog(d):
    wait_for(lambda: d.active() not in (None, d.window.id), "the dialog")
    return d.dpy.create_resource_object("window", d.active())


def closed(d):
    wait_for(lambda: d.active() == d.window.id, "it is closed")


def press(d, *names):
    """One after the other."""
    for name in names:
        d.type_key(name)


def test_hidden_network(desk):
    nm = service(desk, NetworkManager, points=(), saved=())
    open_page(desk, "network")
    click(desk, LEFT + 40, LIST + 68 + 18)
    dialog(desk)
    desk.type("Secret Place")
    press(desk, "Tab", "Tab")
    desk.type("short")
    desk.type_key("Return")
    desk.type("butlonger")
    assert not nm.called("AddAndActivateConnection"), "WPA has at least eight letters"
    desk.type_key("Return")
    closed(desk)
    (path, (settings, device, point)), = wait_for(lambda: nm.called("AddAndActivateConnection"), "joining")
    assert settings == {"802-11-wireless": {"ssid": ("ay", b"Secret Place"), "hidden": ("b", True)},
                        "802-11-wireless-security": {"key-mgmt": ("s", "wpa-psk"), "psk": ("s", "shortbutlonger")}}
    assert (device, point) == (WIFI, "/")
    assert "shortbut" not in desk.output(), "passwords don't belong into logs"


def test_company_network(desk):
    nm = service(desk, NetworkManager, points=(("Office", 90, EAP),), saved=())
    open_page(desk, "network")
    click(desk, LEFT + 150, LIST + 26)
    dialog(desk)
    desk.type("me@example.org")
    desk.type_key("Tab")
    desk.type("word")
    press(desk, "Tab", "Tab", "Tab")
    desk.type("radius.example.org")
    desk.type_key("Return")
    closed(desk)
    (_, (settings, _, point)), = wait_for(lambda: nm.called("AddAndActivateConnection"), "joining")
    assert settings["802-1x"] == {
        "eap": ("as", ["peap"]), "phase2-auth": ("s", "mschapv2"), "identity": ("s", "me@example.org"),
        "password": ("s", "word"), "system-ca-certs": ("b", True), "domain-suffix-match": ("s", "radius.example.org")}
    assert settings["802-11-wireless-security"] == {"key-mgmt": ("s", "wpa-eap")}
    assert settings["802-11-wireless"] == {"ssid": ("ay", b"Office")} and point == nm.point(0)


@pytest.fixture
def nmcli(desk):
    """Pretends to be NetworkManager's program; returns what it was called with."""
    folder, log = desk.tmp_path / "bin", desk.tmp_path / "nmcli.log"
    folder.mkdir()
    (folder / "nmcli").write_text(f"""#!{sys.executable}
import json, sys
given = sys.argv[1:]
if "--ask" in given:
    print("Secrets are required", flush=True)
    print("Password (vpn.secrets.password): ", end="", flush=True)
    given.append(sys.stdin.readline())
with open({str(log)!r}, "a", encoding="utf-8") as file:
    print(json.dumps(given), file=file)
if "--get-values" in given:
    print("manual\\n192.0.2.7/24\\n192.0.2.1\\n")
if "wrong\\n" in given:
    sys.exit(4)
""", encoding="utf-8")
    (folder / "nmcli").chmod(0o755)
    desk.env["PATH"] = f"{folder}:{desk.env['PATH']}"
    return lambda: [json.loads(line) for line in log.read_text(encoding="utf-8").splitlines()] if log.exists() else []


def test_fixed_address(desk, nmcli):
    service(desk, NetworkManager, points=(), saved=(), cable=True)
    open_page(desk, "network")
    desk.window.configure(height=440)  # so that there is an end to scroll to
    wait_for(lambda: desk.window.get_geometry().height == 440, "a low window")
    rest(desk)
    for _ in range(40):  # more than enough to the end of the page
        x, y = corner(desk)
        desk.click(x + LEFT + 20, y + TOP + 20, 5)
    rest(desk)
    click(desk, LEFT + 40, desk.window.get_geometry().height - 12 - 18)
    dialog(desk)
    assert len(nmcli()) == 1, "it asks what is set now"
    desk.type_key("Tab")
    press(desk, "End", *["BackSpace"] * 4)  # 192.0.2.7/24 to 192.0.2.
    desk.type("8")
    desk.type_key("Return")
    desk.type("/16")
    desk.type_key("Tab")
    desk.type_key("Tab")
    desk.type("9.9.9.9 1.1.1.1")
    desk.type_key("Return")
    closed(desk)
    wait_for(lambda: len(nmcli()) == 3, "changed and up")
    assert nmcli()[1] == ["connection", "modify", "uuid", "cable-uuid", "ipv4.addresses", "192.0.2.8/16",
                          "ipv4.gateway", "192.0.2.1", "ipv4.method", "manual", "ipv4.dns", "9.9.9.9,1.1.1.1",
                          "ipv4.ignore-auto-dns", "yes"]
    assert nmcli()[2] == ["connection", "up", "uuid", "cable-uuid", "ifname", "test0"]


def test_vpn(desk, nmcli):
    nm = service(desk, NetworkManager, points=(), saved=(), vpns=("Work",))
    open_page(desk, "network")
    row = LIST + 68 + 48 + 26 + 26
    click(desk, LEFT + 150, row)
    rest(desk)
    desk.type("pw")
    desk.type_key("Return")
    wait_for(nmcli, "starting it")
    assert nmcli() == [["--ask", "--wait", "60", "connection", "up", "uuid", "Work-uuid", "pw\n"]]
    nm.vpn_started(0)
    rest(desk)
    click(desk, LEFT + 150, row)
    wait_for(lambda: nm.called("DeactivateConnection") == [(NM_PATH, (f"{NM_PATH}/ActiveConnection/100",))], "stopped")
    nm.vpn_started(0, on=False)
    rest(desk)
    click(desk, LEFT + room(desk) - 6 - 16 - 20, row)
    wait_for(lambda: nm.called("Delete") == [(f"{NM_PATH}/Settings/100", ())], "removed")


def test_bluetooth(desk):
    bluez = service(desk, BlueZ)
    open_page(desk, "bluetooth")
    click(desk, LEFT + 20, TOP + 18)
    wait_for(lambda: bluez.objects[ADAPTER]["org.bluez.Adapter1"]["Powered"][1] is True, "on")
    rest(desk)
    click(desk, LEFT + 150, TOP + 48 + 26)
    wait_for(lambda: bluez.called("Connect") == [(ADAPTER + "/dev_1", ())], "the headset")


@pytest.mark.parametrize("same", [True, False])
def test_pairing(desk, same):
    """Only when the user says that both show the same code."""
    bluez, device = service(desk, BlueZ), ADAPTER + "/dev_2"
    bluez.objects[ADAPTER]["org.bluez.Adapter1"]["Powered"] = ("b", True)
    open_page(desk, "bluetooth")
    new = TOP + 48 + 80 + 26
    click(desk, LEFT + 40, new + 80 + 18)
    wait_for(lambda: bluez.called("StartDiscovery"), "a search")
    rest(desk)
    click(desk, LEFT + 150, new + 30)
    wait_for(lambda: bluez.called("Pair") == [(device, ())], "pairing")
    rest(desk)
    assert bluez.objects[device][DEVICE]["Paired"][1] is False, "not without an answer"
    click(desk, LEFT + (40 if same else 170 + 12 + 40), new + TEXT + 18)
    if same:
        wait_for(lambda: bluez.called("Connect") == [(device, ())], "paired and connected")
        assert bluez.objects[device][DEVICE]["Trusted"] == ("b", True)
    else:
        wait_for(lambda: bluez.called("CancelPairing") == [(device, ())], "cancelled")
        assert not bluez.called("Connect")
    wait_for(lambda: bluez.called("UnregisterAgent"), "nobody else can pair")
    desk.program.terminate()
    assert desk.program.wait(TIMEOUT) == 0


def test_forgetting_a_device(desk):
    bluez = service(desk, BlueZ)
    open_page(desk, "bluetooth")
    click(desk, LEFT + room(desk) - 6 - 16 - 20, TOP + 48 + 32)
    wait_for(lambda: bluez.called("RemoveDevice") == [(ADAPTER, (ADAPTER + "/dev_1",))], "forgotten")


def test_options_of_a_device(desk):
    bluez, device = service(desk, BlueZ), ADAPTER + "/dev_1"
    bluez.objects[ADAPTER]["org.bluez.Adapter1"].update(Powered=("b", True), Alias=("s", "computer"))
    open_page(desk, "bluetooth")
    click(desk, LEFT + room(desk) - 6 - 16 - 20 - 44, TOP + 48 + 32)
    rest(desk)
    name = TOP + 48 + 80 + TEXT + 18
    click(desk, LEFT + 60, name)
    desk.keys("Control_L", "a")
    for letter in "mine":
        desk.type_key(letter)
    desk.type_key("Return")
    wait_for(lambda: bluez.objects[device][DEVICE]["Alias"] == ("s", "mine"), "its name here")
    rest(desk)
    click(desk, LEFT + 20, name + 48)
    wait_for(lambda: bluez.objects[device][DEVICE].get("Trusted") == ("b", True), "it may connect by itself")
    rest(desk)
    click(desk, LEFT + 20, name + 2 * 48)
    wait_for(lambda: bluez.objects[device][DEVICE].get("Blocked") == ("b", True), "blocked")


def test_cable(desk):
    nm = service(desk, NetworkManager, points=(), saved=(), cable=True)
    open_page(desk, "network")
    x, y = corner(desk)
    switch = LIST + 68 + 48 + VPN + 26 + 18

    def addresses():
        return desk.pixels(x + LEFT + room(desk) // 2, y + switch + 30 + 6, room(desk) // 2, 34)
    before = addresses()
    nm.change(NM_PATH + "/IP4Config/1", f"{NM}.IP4Config",
              AddressData=("aa{sv}", [{"address": ("s", "198.51.100.77"), "prefix": ("u", 8)}]))
    wait_for(lambda: addresses() != before, "the new address")
    rest(desk)
    click(desk, LEFT + 20, switch)
    wait_for(lambda: nm.called("Disconnect") == [(CABLE, ())], "disconnected")
    nm.change(CABLE, f"{NM}.Device", State=("u", 30))
    rest(desk)
    click(desk, LEFT + 20, switch)
    wait_for(lambda: nm.called("ActivateConnection") == [(NM_PATH, ("/", CABLE, "/"))], "connected")


def test_sound(desk):
    program, pactl = shutil.which("pulseaudio"), shutil.which("pactl")
    if not program or not pactl:
        pytest.skip("pulseaudio is needed to test the sound")
    desk.start([program, "-n", "--daemonize=no", "--exit-idle-time=-1", "--use-pid-file=no",
                "--disable-shm=yes", "--load=module-null-sink sink_name=test",
                "--load=module-null-sink sink_name=other",
                "--load=module-native-protocol-unix auth-anonymous=1 "
                f"socket={desk.sockets}/pulse-socket"])
    wait_for((desk.sockets / "pulse-socket").exists, "the sound server")

    def ask(what):
        return subprocess.run([pactl, what, "test"], env=desk.env, check=True, text=True,
                              capture_output=True, timeout=TIMEOUT).stdout

    open_page(desk, "sound")
    volume = TOP + 48 + 26
    click(desk, LEFT + 60, volume + 14)
    wait_for(lambda: int(ask("get-sink-volume").split("%")[0].split()[-1]) < 25, "quieter")
    rest(desk)
    click(desk, LEFT + 20, volume + 40 + 18)
    wait_for(lambda: "yes" in ask("get-sink-mute"), "silence")

    desk.start([shutil.which("pacat"), "--client-name=Player", "/dev/zero"])

    def program(what):
        found = subprocess.run([pactl, "list", "sink-inputs"], env=desk.env, check=True, text=True,
                               capture_output=True, timeout=TIMEOUT).stdout
        return next((line for line in found.splitlines() if line.strip().startswith(what)), "")
    wait_for(lambda: "100%" in program("Volume:"), "the player")
    rest(desk)
    player = volume + 40 + 48 + 26 + TEXT + 26  # its name, below the microphone
    click(desk, LEFT + 60, player + 26 + 14)
    wait_for(lambda: program("Volume:") and "100%" not in program("Volume:"), "only the player quieter")
    rest(desk)
    click(desk, LEFT + room(desk) - 20, player + 11)
    wait_for(lambda: "yes" in program("Mute:"), "only the player silent")
    rest(desk)
    pick(desk, TOP + 18, 1)
    wait_for(lambda: subprocess.run([pactl, "get-default-sink"], env=desk.env, check=True, text=True, timeout=TIMEOUT,
                                    capture_output=True).stdout.strip() == "other", "the other output")


def test_taskbar(desk):
    desk.start_settings()
    open_page(desk, "taskbar")
    width = min((room(desk) - 36) // 4, 140)
    click(desk, LEFT + 2 * (width + 12) + 40, TOP + 26 + 30)
    wait_for(lambda: desk.setting("TaskbarEdge") == "left", "the third edge")
    hiding = TOP + 26 + width * 5 // 8 + 22 + 24 + 26 + 18
    rest(desk)
    click(desk, LEFT + room(desk) // 2, hiding)
    wait_for(lambda: desk.setting("TaskbarHiding") == "smart", "the second way to hide")
    rest(desk)
    click(desk, LEFT + 20, hiding + 48 + 56)
    wait_for(lambda: desk.setting("TaskbarSmall") is True, "a small one")
    rest(desk)
    click(desk, LEFT + 20, hiding + 48 + 56 + 48)
    wait_for(lambda: desk.setting("TaskbarFloats") is False, "at the edge")


def feature(name, latitude):
    return {"geometry": {"type": "Point", "coordinates": [20.5, latitude]},
            "properties": {"name": name, "county": "A county", "state": "A state", "countrycode": "PL"}}


def test_weather(desk):
    """Nothing is asked before the user searches; coordinates need no search at all."""
    server = Server()
    try:
        desk.env["NDE_PLACES_SERVER"] = server.url
        server.answer = json.dumps({"features": [feature("Small", 50.25), feature("Hamlet", 51.75)]}).encode()
        desk.start_settings()
        open_page(desk, "weather")
        field = TOP + 56 + 26 + 18
        assert not server.asked
        click_field(desk, LEFT + 60, field)
        desk.type("hamlet")
        desk.type_key("Return")
        wait_for(lambda: server.asked, "a search")
        assert len(server.asked) == 1 and "q=hamlet" in server.asked[0], server.asked
        rest(desk)
        click(desk, LEFT + 60, field + 30 + 6 + 56 + 26)
        wait_for(lambda: desk.setting("WeatherPlace").startswith("51.75;20.50;Hamlet;"), "the second one")
        rest(desk)
        field += 60  # below the key to have no weather
        click_field(desk, LEFT + 60, field)
        for key in "4 9 period 5 comma space 1 9 period 2 5".split():
            desk.type_key(key)
        desk.type_key("Return")
        wait_for(lambda: desk.setting("WeatherPlace").startswith("49.50;19.25;"), "the coordinates")
        rest(desk)
        click(desk, LEFT + 40, TOP + 56 + 18)
        wait_for(lambda: desk.setting("WeatherPlace") == "", "no weather")
        assert len(server.asked) == 1
    finally:
        server.close()


def clipboard(d):
    window = d.root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
    name, utf8 = d.dpy.intern_atom("CLIPBOARD"), d.dpy.intern_atom("UTF8_STRING")
    window.convert_selection(name, utf8, name, X.CurrentTime)
    d.dpy.sync()
    text = wait_for(lambda: window.get_full_property(name, X.AnyPropertyType), "the clipboard").value
    return text.decode()


def test_about(desk):
    """Everything about the computer can be copied, for a report."""
    open_page(desk, "about")
    tabs = 24 + 96 + 18
    click(desk, LEFT + room(desk) - 80, tabs)
    wait_for(lambda: desk.dpy.get_selection_owner(desk.dpy.intern_atom("CLIPBOARD")) != X.NONE, "it is copied")
    text = clipboard(desk)
    assert "Nexo Desktop Environment" in text and "NexoWM" in text
    assert f"{os.uname().sysname} {os.uname().release}" in text
    x, y = corner(desk)
    seen = {desk.root.get_image(x + LEFT, y + tabs + 40, 400, 300, X.ZPixmap, 0xffffffff).data}
    for tab in (1, 2):
        rest(desk)
        click(desk, LEFT + 40 + 75 * tab, tabs)
        rest(desk)
        seen.add(desk.root.get_image(x + LEFT, y + tabs + 40, 400, 300, X.ZPixmap, 0xffffffff).data)
    assert len(seen) == 3, "the system, the credits and the license"


def test_all_pages_without_any_service(desk):
    """Every page says what is missing; sizes and closing work."""
    open_page(desk, "nonsense")  # the first page
    pictures = set()
    click(desk, 100, 12 + 8 + 26 + 18)  # the first page, and the keyboard to the list
    for _ in range(17):
        rest(desk)
        x, y = corner(desk)
        pictures.add(desk.root.get_image(x + LEFT, y + 30, 300, 32, X.ZPixmap, 0xffffffff).data)
        desk.type_key("Down")
    assert len(pictures) == 17, "each page has its own title"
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
    themes = TOP + 60 + 26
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
    desk.setting("Accent", ("s", "#12ab34"))
    wait_for(lambda: "accent=12AB34" in shared(), "a colour of the user's own")
    desk.setting("Accent", ("s", "violet"))
    wait_for(lambda: shared() == "oled violet round", "ours again")
    click(desk, LEFT + 40, accents + 44 + 24 + 26 + 18)
    wait_for(lambda: shared() == "oled violet square", "other corners")
    assert desk.setting("Style") == "reliefui"
    rest(desk)
    click(desk, LEFT + 60, STYLES + 36 + 12 + 2 * TEXT + 30)
    wait_for(lambda: desk.setting("Style") == "adwaita", "the first style")
    wait_for(lambda: shared().startswith("oled violet square plane="), "its colours for the title bars")


def test_palettes(desk):
    """A ready palette colours the desktop; our own theme puts it away."""
    desk.start_settings()
    open_page(desk, "appearance")
    look_part(desk, 1)
    look = desk.dpy.intern_atom("_NEXO_THEME")
    click(desk, LEFT + 60, TOP + 60 + TEXT + 12 + 40)
    wait_for(lambda: desk.setting("Style").startswith("colours-nexo-"), "the first palette")
    wait_for(lambda: b"plane=1F1C40" in desk.root.get_full_property(look, X.AnyPropertyType).value, "for the title bars")
    assert desk.setting("Theme") == "dark" and desk.setting("Accent") == "#8b5cf6"
    assert len(list((desk.tmp_path / "data/ntk/themes").iterdir())) == 1
    rest(desk)
    look_part(desk, 0)
    click(desk, LEFT + 60, TOP + 60 + 26 + 30)
    wait_for(lambda: desk.setting("Style") == "reliefui" and desk.setting("Theme") == "light", "the light theme")


PALETTE_KEYS = TOP + 60 + TEXT + 12 + 3 * (104 + 22 + 12) + 18  # below three rows of ready ones


def open_palettes(d):
    d.start_settings()
    open_page(d, "appearance")
    look_part(d, 1)


def test_own_palette(desk):
    """One that the user has made can be used at once, changed and removed."""
    open_palettes(desk)
    themes = desk.tmp_path / "data/ntk/themes"
    click(desk, LEFT + 60, PALETTE_KEYS)
    wait_for(lambda: desk.active() not in (None, 0, desk.window.id), "the window for colours")
    time.sleep(0.3)
    desk.type("Evening")
    desk.type_key("Return")
    wait_for(lambda: desk.setting("Style").startswith("colours-evening-"), "it is used")
    assert json.loads((themes / f"{desk.setting('Style')}.theme.json").read_text().replace("  // Made by NexoSettings: only colours.\n", ""))["name"] == "Evening"
    wait_for(lambda: desk.active() == desk.window.id, "back in the settings")
    rest(desk)


def test_palette_of_kde(desk):
    file = desk.tmp_path / "Their.colors"
    file.write_text("[General]\nName=Their Blue\n[Colors:Window]\nBackgroundNormal=16,32,64\nForegroundNormal=255,255,255\n"
                    "[Colors:View]\nBackgroundNormal=8,16,32\n[Colors:Button]\nBackgroundNormal=32,64,96\n"
                    "[Colors:Selection]\nBackgroundNormal=255,128,0\n", encoding="utf-8")
    open_palettes(desk)
    click(desk, LEFT + 260, PALETTE_KEYS)
    wait_for(lambda: desk.active() not in (None, 0, desk.window.id), "the file chooser")
    rest(desk)
    desk.type(str(file))
    desk.type_key("Return")
    wait_for(lambda: desk.setting("Style").startswith("colours-their-blue-"), "its colours")
    assert desk.setting("Accent") == "#ff8000" and desk.setting("Theme") == "dark"


def add_style(d, name, text):
    file = d.tmp_path / name
    file.write_text(text, encoding="utf-8")
    d.start_settings()
    open_page(d, "appearance")
    click(d, LEFT + 80, STYLES + 18)
    wait_for(lambda: d.active() not in (None, 0, d.window.id), "the file chooser")
    rest(d)
    d.type(str(file))
    d.type_key("Return")
    wait_for(lambda: d.active() == d.window.id, "the chooser is gone")
    rest(d)
    return d.tmp_path / "data/ntk/themes"


def test_own_style(desk):
    """A file of NTK's becomes the style of the whole desktop, and can be removed again."""
    folder = add_style(desk, "My Style.theme.json",
                       '{"name": "Mine", "extends": "flat", "colors": {"plane": "#123456"}}')
    wait_for(lambda: desk.setting("Style") == "my-style", "added and chosen")
    look = desk.dpy.intern_atom("_NEXO_THEME")
    wait_for(lambda: b"plane=123456" in desk.root.get_full_property(look, X.AnyPropertyType).value, "for the title bars")
    assert [p.name for p in folder.iterdir()] == ["my-style.theme.json"]
    click(desk, LEFT + 170 + 12 + 60, STYLES + 18)
    wait_for(lambda: desk.setting("Style") == "reliefui", "our own again")
    wait_for(lambda: not list(folder.iterdir()), "it is gone")


def test_broken_style(desk):
    folder = add_style(desk, "bad.json", '{"name": "Bad",\n"colors": {"nothing": 1}}')
    assert desk.setting("Style") == "reliefui" and not folder.exists()
    assert desk.program.poll() is None


def test_lock(desk):
    programs = desk.tmp_path / "bin"
    programs.mkdir()
    lock = programs / "nexo-lock"
    lock.write_text(f'#!/bin/sh\ntouch "{desk.tmp_path}/locked"\n', encoding="utf-8")
    lock.chmod(0o755)
    desk.env["PATH"] = f"{programs}:{desk.env['PATH']}"
    desk.start_settings()
    open_page(desk, "lock")
    pick(desk, TOP + TEXT + 18, 1)
    wait_for(lambda: desk.setting("LockAfter") == 15, "the next one after ten minutes")
    click(desk, LEFT + 20, TOP + TEXT + 48 + 18)
    wait_for(lambda: desk.setting("LockOnSleep") is False, "off")
    rest(desk)
    click(desk, LEFT + 80, TOP + TEXT + 96 + 18)
    wait_for(lambda: (desk.tmp_path / "locked").exists(), "locked")
    # What is behind it: three choices below the heading.
    click(desk, LEFT + 470, TOP + TEXT + 96 + 18 + 73)
    wait_for(lambda: desk.setting("LockBackground") == "colour", "only a colour")


def test_controllers(desk):
    """Which there are, what they press, and what their keys do. Without devices, see NDE_PADS_SCRIPT."""
    script = desk.tmp_path / "script"
    script.write_text("pad aa:bb playstation DualSense Wireless Controller\n", encoding="utf-8")
    desk.env["NDE_PADS_SCRIPT"] = str(script)
    conf = desk.tmp_path / "nexo" / "pads.conf"
    open_page(desk, "controllers")
    before = desk.pixels(*corner(desk), 800, 260)
    with script.open("a", encoding="utf-8") as lines:
        lines.write("press aa:bb south\n")
    wait_for(lambda: desk.pixels(*corner(desk), 800, 260) != before, "the page says what was pressed")
    click(desk, 300, 198)  # a mouse at once
    wait_for(lambda: conf.exists() and "mouse-at-once=yes" in conf.read_text(encoding="utf-8"), "it is kept")
    assert "profile=Standard\n" in conf.read_text(encoding="utf-8")
    click(desk, 700, 148)  # its profile: the next one
    press(desk, "Down", "Return")
    wait_for(lambda: "pad=aa:bb\nuses=Media\nmouse-at-once=yes\n" in conf.read_text(encoding="utf-8"), "another profile")


def programs(d, **scripts):
    """Programs of the system that note how they were called, and answer as told."""
    folder = d.tmp_path / "bin"
    folder.mkdir(exist_ok=True)
    for name, script in scripts.items():
        file = folder / name.replace("_", "-")
        file.write_text(f'#!/bin/sh\necho "$(basename "$0") $*" >> "{d.tmp_path}/called"\n{script}\n', encoding="utf-8")
        file.chmod(0o755)
    d.env["PATH"] = f"{folder}:{d.env['PATH']}"


def called(d):
    file = d.tmp_path / "called"
    return file.read_text(encoding="utf-8").splitlines() if file.exists() else []


def test_clock(desk):
    state = desk.tmp_path / "ntp"
    state.write_text("yes", encoding="utf-8")
    programs(desk, timedatectl=f"""case $1 in
        show) printf 'Timezone=Europe/Warsaw\\nCanNTP=yes\\nNTP=%s\\nNTPSynchronized=yes\\n' "$(cat {state})";;
        list-timezones) printf 'Africa/Cairo\\nEurope/Berlin\\nEurope/Warsaw\\nUTC\\n';;
        set-ntp) echo no > {state};;
        set-timezone) echo 'Access denied' >&2; exit 1;; esac""")
    open_page(desk, "date-time")
    wait_for(lambda: "timedatectl list-timezones" in called(desk), "its questions")
    rest(desk)
    switch = TOP + 52 + 18
    click(desk, LEFT + 20, switch)
    wait_for(lambda: "timedatectl set-ntp false" in called(desk), "by hand")
    rest(desk)
    field = TOP + 52 + 48 + 26 + 18
    click_field(desk, LEFT + 60, field)
    desk.type("2026-02-30 10:00")
    desk.type_key("Return")
    rest(desk)
    assert not any("set-time " in line for line in called(desk)), "there is no such day"
    click_field(desk, LEFT + 60, field)
    desk.keys("Control_L", "a")
    desk.type("2026-02-28 10:00")
    desk.type_key("Return")
    wait_for(lambda: "timedatectl set-time 2026-02-28 10:00:00" in called(desk), "the time")
    rest(desk)
    pick(desk, field + 48 + 26 + 48, -1)
    wait_for(lambda: "timedatectl set-timezone Europe/Berlin" in called(desk), "the zone")


def test_printers(desk):
    programs(desk, lpstat="""printf 'printer Laser is idle.  enabled\\nprinter Ink disabled since now -\\n\\tpaper\\n'
        printf 'system default destination: Laser\\nInk-7 me 1024 now\\n'""", lpoptions="", cancel="")
    open_page(desk, "printers")
    wait_for(lambda: called(desk), "the question")
    rest(desk)
    click(desk, LEFT + 100, TOP + TEXT + 56 + 28)
    wait_for(lambda: "lpoptions -d Ink" in called(desk), "the usual one")
    rest(desk)
    click(desk, LEFT + room(desk) - 26, TOP + TEXT + 2 * 56 + 12 + 26 + 28)
    wait_for(lambda: "cancel Ink-7" in called(desk), "not printed")


def test_power(desk):
    programs(desk, powerprofilesctl="""printf '  performance:\\n    Driver: x\\n\\n* balanced:\\n\\n  power-saver:\\n'""",
             nexo_lock_watch="")
    desk.start_settings()
    open_page(desk, "power")
    wait_for(lambda: called(desk), "the question")
    rest(desk)
    click(desk, LEFT + 40, TOP + 26 + 18)
    wait_for(lambda: "powerprofilesctl set power-saver" in called(desk), "saves energy")
    rest(desk)
    first = TOP + 26 + 60 + 26 + 18
    pick(desk, first, -1)
    wait_for(lambda: desk.setting("ScreenOffAfter") == 5, "a dark screen")
    rest(desk)
    pick(desk, first + 48, 6)
    wait_for(lambda: desk.setting("SleepAfter") == 30, "sleep")


def test_shortcuts(desk):
    config = desk.tmp_path / "nexo/nexowm.conf"
    desk.env["PATH"] = f"{os.path.dirname(os.environ['NEXOWM'])}:{desk.env['PATH']}"
    open_page(desk, "shortcuts")
    rest(desk)

    def keys():
        text = config.read_text(encoding="utf-8")
        return set(text.split("[keys]\n")[1].splitlines()) if "[keys]" in text else set()

    def line(number):
        return TOP + 56 + number * 42 + 18
    right = LEFT + room(desk) - 60
    click(desk, right, line(1))  # the quick settings, of Super+A
    rest(desk)
    desk.type_key("b")
    rest(desk)
    assert not keys(), "a letter alone"
    desk.keys("Super_L", "d")  # which the window manager has for itself
    wait_for(lambda: {k.replace(" ", "") for k in keys()} == {"Super+A=none", "Super+D=quick-settings"}, "saved")
    rest(desk)
    click(desk, right, line(2))
    rest(desk)
    desk.type_key("Escape")
    rest(desk)
    assert len(keys()) == 2, "as it was"


def look_part(d, number):
    """Colours, palettes, fonts, programs, icons, cursors."""
    click(d, LEFT + room(d) * (2 * number + 1) // 12, TOP + 18)
    rest(d)


def test_fonts(desk):
    """One of those that are there, and letters in black and white."""
    desk.start_settings()
    open_page(desk, "appearance")
    look_part(desk, 2)
    pick(desk, TOP + 60 + 18, 1)
    font = wait_for(lambda: desk.setting("Font"), "the first font of the list")
    assert "," not in font
    rest(desk)
    click(desk, LEFT + 20, TOP + 60 + 2 * 48 + TEXT + 18)
    wait_for(lambda: desk.setting("ClearText") is True, "clear letters")


def cursor(colour, side=32):
    """A file of Xcursor with one picture in one colour."""
    kind = 0xFFFD0002
    return (b"Xcur" + struct.pack("<6I", 16, 0x10000, 1, kind, side, 28)
            + struct.pack("<9I", 36, kind, side, 1, side, side, 0, 0, 0) + struct.pack("<I", 0xFF000000 | colour) * side * side)


def add_file(archive, name, data=b"", link=None):
    info = tarfile.TarInfo(name)
    info.size = len(data)
    if link:
        info.type, info.linkname = tarfile.SYMTYPE, link
    archive.addfile(info, io.BytesIO(data))


def test_cursors(desk):
    theme = desk.tmp_path / "data/icons/Red/cursors"
    theme.mkdir(parents=True)
    (theme / "left_ptr").write_bytes(cursor(0xFF0000))
    desk.start_settings()
    open_page(desk, "appearance")
    look_part(desk, 5)
    x, y = corner(desk)
    first = TOP + 60 + 26 + TEXT + 48  # below the keys to add more
    step = (room(desk) + 12) // 2
    assert "ff0000" in desk.pixels(x + LEFT + step, y + first, 196, 84), "it is shown"
    click(desk, LEFT + step + 90, first + 40)
    wait_for(lambda: desk.setting("CursorTheme") == "Red", "chosen")
    rest(desk)
    pick(desk, first + 96 + 18, 3)
    wait_for(lambda: desk.setting("CursorSize") == 48, "a size")


def import_archive(d, archive):
    """Gives the archive to the page about cursors, with an older theme there already."""
    old = d.tmp_path / ".icons/Blue/cursors"
    old.mkdir(parents=True)
    (old / "left_ptr").write_bytes(cursor(0x00FF00))
    d.start_settings()
    open_page(d, "appearance")
    look_part(d, 5)
    click(d, LEFT + 80, TOP + 60 + 26 + TEXT + 18)
    wait_for(lambda: d.active() not in (None, 0, d.window.id), "the file chooser")
    rest(d)
    d.type(str(archive))
    d.type_key("Return")
    return old


def test_import_a_theme(desk):
    packed = desk.tmp_path / "blue.tar.gz"
    with tarfile.open(packed, "w:gz") as archive:
        add_file(archive, "pack/Blue/cursors/left_ptr", cursor(0x0000FF))
        add_file(archive, "pack/Blue/cursors/default", link="left_ptr")
        add_file(archive, "pack/Blue/cursors/bad", link="/etc/passwd")
    now = import_archive(desk, packed)
    wait_for(lambda: desk.setting("CursorTheme") == "Blue", "added and chosen")
    assert (now / "left_ptr").read_bytes() == cursor(0x0000FF), "in place of the old one"
    assert (now / "default").is_symlink() and not (now / "bad").is_symlink()
    assert (desk.tmp_path / "data/Trash/files/Blue/cursors/left_ptr").read_bytes() == cursor(0x00FF00)
    assert [p.name for p in (desk.tmp_path / ".icons").iterdir()] == ["Blue"], "nothing left over"


def test_import_a_hostile_archive(desk):
    packed = desk.tmp_path / "bad.tar.gz"
    with tarfile.open(packed, "w:gz") as archive:
        add_file(archive, "Blue/cursors/left_ptr", cursor(0x0000FF))
        add_file(archive, "../outside", b"x")
        add_file(archive, "Blue/cursors/way", link="/")
        add_file(archive, f"Blue/cursors/way{desk.tmp_path}/through", b"x")
    old = import_archive(desk, packed)
    wait_for(lambda: desk.active() == desk.window.id, "the chooser is gone")
    rest(desk)
    wait_for(lambda: [p.name for p in (desk.tmp_path / ".icons").iterdir()] == ["Blue"], "tidied up")
    assert (old / "left_ptr").read_bytes() == cursor(0x00FF00) and desk.setting("CursorTheme") == "", "as it was"
    assert not (desk.tmp_path / ".icons/outside").exists() and not (desk.tmp_path / "through").exists()


def test_icon_of_the_window(desk):
    icons = desk.tmp_path / "data/icons/Test/apps"
    icons.mkdir(parents=True)
    (icons.parent / "index.theme").write_text("[Icon Theme]\nName=Test\nDirectories=apps\n[apps]\nSize=48\nType=Scalable\n"
                                              "MinSize=8\nMaxSize=512\n", encoding="utf-8")
    (icons / "org.nexodesktop.Settings.svg").write_text('<svg xmlns="http://www.w3.org/2000/svg" width="48" height="48">'
                                                  '<rect width="24" height="48" fill="#ff8000"/></svg>', encoding="utf-8")
    desk.env["NTK_ICON_THEME"] = "Test"
    open_page(desk, "about")
    icon = desk.window.get_full_property(desk.dpy.intern_atom("_NET_WM_ICON"), X.AnyPropertyType).value
    assert list(icon[:2]) == [24, 24] and icon[2 + 12 * 24 + 4] == 0xFFFF8000 and icon[2 + 12 * 24 + 20] >> 24 == 0


def test_gallery(desk):
    folder = desk.tmp_path / "Pictures"
    folder.mkdir()
    red, green = (png(folder / f"{name}.png", [[name] * 4] * 4) for name in ("ff0000", "00ff00"))
    desk.start_settings()
    open_page(desk, "background")
    first = TOP + 225 + 12 + 60 + 48  # below the preview, the two parts and the folders
    x, y = corner(desk)
    # Sorted by their names: green, red.
    wait_for(lambda: "00ff00" in desk.pixels(x + LEFT, y + first, 144, 90), "a small picture")
    click(desk, LEFT + (room(desk) + 12) // 3 + 70, first + 45)
    wait_for(lambda: desk.setting("Wallpaper") == red and desk.setting("WallpaperFolder") == str(folder), "chosen")
    rest(desk)
    first += 48  # how it fits is above now
    pick(desk, first + 90 + 12 + 18, 2)
    wait_for(lambda: desk.setting("WallpaperEvery") == 5, "it changes by itself")
    rest(desk)
    click(desk, LEFT + 70, first + 45)
    wait_for(lambda: desk.setting("Wallpaper") == green, "the other one")


def test_remove_from_the_gallery(desk):
    """Only what was added there; it goes to the trash."""
    folder = desk.tmp_path / "data/backgrounds"
    folder.mkdir(parents=True)
    red = png(folder / "red.png", [["ff0000"] * 4] * 4)
    desk.start_settings()
    desk.setting("Wallpaper", ("s", red))
    open_page(desk, "background")
    rest(desk)
    x, y = corner(desk)
    first = TOP + 225 + 12 + 60 + 48 + 48
    wait_for(lambda: "ff0000" in desk.pixels(x + LEFT, y + first, 144, 90), "a small picture")
    desk.click(x + LEFT + 70, y + first + 45, number=3)
    time.sleep(0.4)
    desk.type_key("Down")
    desk.type_key("Down")
    desk.type_key("Return")
    wait_for(lambda: desk.setting("Wallpaper") == "", "no longer the background")
    assert not Path(red).exists()
    assert (desk.tmp_path / "data/Trash/files/red.png").exists()


def test_themes_of_programs(desk):
    (desk.tmp_path / ".themes/Theirs/gtk-3.0").mkdir(parents=True)
    (desk.tmp_path / ".themes/Theirs/gtk-3.0/gtk.css").write_text("", encoding="utf-8")
    (desk.tmp_path / "data/icons/Pictures").mkdir(parents=True)
    (desk.tmp_path / "data/icons/Pictures/index.theme").write_text(
        "[Icon Theme]\nName=P\nDirectories=16\n", encoding="utf-8")
    desk.start_settings()
    open_page(desk, "appearance")
    first = TOP + 60 + 18
    gtk, qt = first, first + 48
    look_part(desk, 4)
    pick(desk, first, 1)
    wait_for(lambda: desk.setting("IconTheme") == "Pictures", "other icons")
    look_part(desk, 3)
    pick(desk, gtk, 2)
    wait_for(lambda: desk.setting("GtkTheme") == "Theirs", "another theme")
    click(desk, LEFT + 20, qt)
    wait_for(lambda: desk.setting("QtColours") is False, "Qt is left alone")
    rest(desk)
    x, y = corner(desk)
    colours = desk.pixels(x + LEFT + 400, y + 24, 100, 30)  # beside the title
    assert all(int(c[:2], 16) < 0x40 for c in colours), "dark as well"


def pick(d, y, downs):
    """Opens the list in the line at y, and takes the entry that many below the current one (or above)."""
    click(d, LEFT + room(d) - 60, y)
    rest(d)
    for _ in range(abs(downs)):
        d.type_key("Down" if downs > 0 else "Up")
    d.type_key("Return")
    rest(d)


def xrandr(d, *command):
    return subprocess.run(["xrandr", *command], env=d.env, check=True, capture_output=True, text=True,
                          timeout=TIMEOUT).stdout


def size(d):
    g = d.dpy.screen().root.get_geometry()
    return g.width, g.height


def test_displays(desk):
    """New displays have to be confirmed, or they go back."""
    before = size(desk)
    name = next(line.split()[0] for line in xrandr(desk).splitlines() if " connected" in line)
    xrandr(desk, "--newmode", "small", "63.50", *"1024 1072 1176 1328 768 771 775 798".split())
    xrandr(desk, "--addmode", name, "small")
    desk.start_settings()
    open_page(desk, "displays")
    resolution = TOP + 220 + 12 + 18
    apply = TOP + 220 + 12 + 4 * 48 + 18
    question = TOP + 2 * TEXT + 18

    def change():
        pick(desk, resolution, 1)
        assert size(desk) == before, "not before it is applied"
        click(desk, LEFT + 40, apply)
        wait_for(lambda: size(desk) == (1024, 768), "the other resolution")
        rest(desk)
    change()
    click(desk, LEFT + 170 + 12 + 40, question)
    wait_for(lambda: size(desk) == before, "back when asked")
    assert desk.setting("Displays") == ""
    rest(desk)
    change()
    time.sleep(12)
    wait_for(lambda: size(desk) == before, "back without an answer")
    rest(desk)
    change()
    click(desk, LEFT + 40, question)
    wait_for(lambda: desk.setting("Displays").startswith(f"{name}=1024x768@"), "kept")
    assert size(desk) == (1024, 768)


def test_displays_go_back_with_the_window(desk):
    before = size(desk)
    name = next(line.split()[0] for line in xrandr(desk).splitlines() if " connected" in line)
    xrandr(desk, "--newmode", "small", "63.50", *"1024 1072 1176 1328 768 771 775 798".split())
    xrandr(desk, "--addmode", name, "small")
    open_page(desk, "displays")
    pick(desk, TOP + 220 + 12 + 18, 1)
    click(desk, LEFT + 40, TOP + 220 + 12 + 4 * 48 + 18)
    wait_for(lambda: size(desk) == (1024, 768), "the other resolution")
    desk.program.terminate()
    assert desk.program.wait(TIMEOUT) == 0
    wait_for(lambda: size(desk) == before, "back")


def test_mouse_and_keyboard(desk):
    desk.start_settings()
    open_page(desk, "mouse")
    click(desk, LEFT + 20, TOP + 26 + 40 + 18)
    wait_for(lambda: desk.setting("MouseAcceleration") is False, "no acceleration")
    click(desk, LEFT + 60, TOP + 26 + 14)
    wait_for(lambda: desk.setting("MouseSpeed") < 60, "a slower pointer")
    desk.program.terminate()
    desk.program.wait(TIMEOUT)
    wait_for(lambda: not desk.prop(desk.root, "_NET_CLIENT_LIST"), "the window is gone")
    open_page(desk, "keyboard")
    pick(desk, TOP + 18, 1)
    wait_for(lambda: desk.setting("KeyboardLayout"), "the first layout of the list")


def test_screensavers_of_xscreensaver(desk):
    """They are beside ours, and the page comes back with the one that was chosen."""
    config = desk.tmp_path / "share/xscreensaver/config"
    program = desk.tmp_path / "libexec/xscreensaver/mine"
    for folder in (config, program.parent):
        folder.mkdir(parents=True)
    program.write_text("#!/bin/sh\n", encoding="utf-8")
    program.chmod(0o755)
    (config / "mine.xml").write_text('<screensaver name="mine" _label="Mine">', encoding="utf-8")
    desk.env["XDG_DATA_DIRS"] = f"{desk.tmp_path / 'share'}:{desk.env['XDG_DATA_DIRS']}"
    desk.env["PATH"] = str(desk.tmp_path)  # without nexo-lock-watch the page says so, in one line
    desk.start_settings()
    desk.setting("Screensaver", ("s", ""))  # no preview, which never rests
    open_page(desk, "screensaver")
    parts = TOP + TEXT + 48 + 36 + 24 + 18
    click(desk, LEFT + room(desk) * 3 // 4, parts)
    rest(desk)
    click(desk, LEFT + 60, parts + 18 + 24 + 18)
    wait_for(lambda: desk.setting("Screensaver") == "xscreensaver:mine", "that of XScreenSaver")


def test_windows(desk):
    """Goes to the window manager's own file, and it takes it at once."""
    conf = desk.tmp_path / "nexo" / "nexowm.conf"
    conf.write_text("# mine\n[general]\nxorg-warning = no\n", encoding="utf-8")
    open_page(desk, "windows")
    click(desk, LEFT + room(desk) - 80, TOP + 26 + 18)
    wait_for(lambda: "focus=sloppy" in conf.read_text(encoding="utf-8"), "the focus")
    click(desk, LEFT + room(desk) - 80, TOP + 26 + 60 + 26 + 18)
    wait_for(lambda: "moving=outline" in conf.read_text(encoding="utf-8"), "windows are moved as an outline")
    click(desk, LEFT + 60, TOP + 3 * (26 + 60) + 30 + 66)  # below how often it has to be shaken
    wait_for(lambda: desk.prop(desk.root, "_NET_NUMBER_OF_DESKTOPS")[0] == 2, "two workspaces")
    text = conf.read_text(encoding="utf-8")
    assert "# mine\n" in text and "xorg-warning = no\n" in text, "the rest stays"


PROGRAM = "[Desktop Entry]\nType=Application\nName={}\nExec=sh\nMimeType=text/plain;\n"


def test_programs(desk):
    folder = desk.tmp_path / "data" / "applications"
    folder.mkdir(parents=True)
    for name in ("Anna", "Berta"):
        (folder / f"{name}.desktop").write_text(PROGRAM.format(name), encoding="utf-8")
    for name in ("Sigma", "Tilda"):
        (folder / f"{name}.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName={name}\nExec=sh\nCategories=TerminalEmulator;\n", encoding="utf-8")
    open_page(desk, "default-apps")
    pick(desk, TOP + TEXT + 18, 1)
    wait_for(lambda: "text/plain=Berta.desktop;" in
             (desk.tmp_path / "mimeapps.list").read_text(encoding="utf-8"), "the other editor")
    rest(desk)
    pick(desk, TOP + TEXT + 48 + 18, 1)
    chosen = desk.tmp_path / "xdg-terminals.list"
    wait_for(lambda: chosen.exists() and chosen.read_text(encoding="utf-8") == "Tilda.desktop\n", "the terminal")
    desk.program.terminate()
    desk.program.wait(TIMEOUT)
    wait_for(lambda: not desk.prop(desk.root, "_NET_CLIENT_LIST"), "the window is gone")
    open_page(desk, "startup")
    pick(desk, TOP + TEXT + 18, 1)
    entry = next(iter(wait_for(lambda: list((desk.tmp_path / "autostart").glob("*.desktop")), "a new entry")))
    assert "Hidden" not in entry.read_text(encoding="utf-8")
    click(desk, LEFT + 20, TOP + TEXT + 48 + 18)
    wait_for(lambda: "Hidden=true" in entry.read_text(encoding="utf-8"), "switched off")


def test_devices(desk):
    open_page(desk, "devices")
    x, y = corner(desk)

    def line():
        return desk.pixels(x + LEFT, y + TOP + 26 + 28, 200, 6)
    before = line()
    service(desk, UPower, devices={"mouse": mouse(82.4)})
    wait_for(lambda: line() != before, "how full the mouse is")


def test_notifications_of_single_programs(desk):
    folder = desk.tmp_path / "data" / "applications"
    folder.mkdir(parents=True)
    (folder / "org.example.chat.desktop").write_text(PROGRAM.format("Zeta"), encoding="utf-8")
    (desk.tmp_path / "nexo").mkdir(exist_ok=True)
    (desk.tmp_path / "nexo/senders.conf").write_text("org.example.chat=chat\nMy%20program=My%20program\n", encoding="utf-8")
    desk.start_settings()
    open_page(desk, "notifications")
    first = TOP + 48 + TEXT + 26 + 18  # a switch, a line and a heading are above
    click(desk, LEFT + 20, first + 48)  # by name: the second one is Zeta
    wait_for(lambda: desk.setting("MutedPrograms") == "org.example.chat", "it is off")
    rest(desk)
    click(desk, LEFT + 20, first)
    wait_for(lambda: desk.setting("MutedPrograms") == "My%20program;org.example.chat", "both are off")
    rest(desk)
    click(desk, LEFT + 20, first + 48)
    wait_for(lambda: desk.setting("MutedPrograms") == "My%20program", "one is on again")


def test_scale(desk):
    """Everything gets larger, this window too, and goes back when nobody confirms it."""
    desk.start_settings()
    open_page(desk, "displays")

    def dots():
        text = desk.root.get_full_text_property(Xatom.RESOURCE_MANAGER) or ""
        return next((line.split()[1] for line in text.splitlines() if line.startswith("Xft.dpi:")), "96")
    pick(desk, TOP + 220 + 12 + 3 * 48 + 18, 2)
    click(desk, LEFT + 40, TOP + 220 + 12 + 4 * 48 + TEXT + 18)
    wait_for(lambda: dots() == "144", "one and a half times as large")
    wait_for(lambda: desk.window.get_geometry().width > 1000, "the window, too")
    wait_for(lambda: dots() == "96", "back without an answer", timeout=20)
    assert desk.setting("Displays") == ""


def test_colour_profile(desk):
    """Those in the folders for them can be chosen."""
    folder = desk.tmp_path / "data/icc"
    folder.mkdir(parents=True)
    (folder / "one.icc").write_bytes(colour_profile("Just measured", (1, 0.8, 0.6)))
    (folder / "broken.icc").write_bytes(b"nothing")
    name = next(line.split()[0] for line in xrandr(desk).splitlines() if " connected" in line)
    desk.start_settings()
    open_page(desk, "displays")
    line = TOP + 220 + 12 + 4 * 48 + 26 + 18
    pick(desk, line, 1)
    wait_for(lambda: desk.setting("ColourProfiles") == f"{name}={folder}/one.icc", "the profile")
    pick(desk, line, -1)
    wait_for(lambda: desk.setting("ColourProfiles") == "", "none")

# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""What plays, on the taskbar: its title, winding, the window with the keys."""

import os
import time

import pytest
from conftest import SCREEN, Desktop, png, wait_for
from jeepney import DBusAddress, new_method_return, new_signal
from system_services import Service

HEIGHT = 48
TOP = SCREEN[1] - HEIGHT
MIDDLE = TOP + HEIGHT // 2
RED = "ff0000"  # the icon of the player
SECOND = 1_000_000
PLAYER = "org.mpris.MediaPlayer2.Player"
PATH = "/org/mpris/MediaPlayer2"
VIEW = (360, 242)


class Player(Service):
    """A program that plays, as MPRIS has it."""

    def __init__(self, address, name="test", status="Playing", entry="red", cover="", length=200 * SECOND,
                 title="A song", track="/track/1", seekable=True):
        self.entry, self.length = entry, length
        self.place, self.since = 50 * SECOND, time.monotonic()
        self.about = {"xesam:title": ("s", title), "xesam:artist": ("as", ["One", "Two"]), "xesam:album": ("s", "All"),
                      "mpris:length": ("x", length), "mpris:trackid": ("s", track), "mpris:artUrl": ("s", cover)}
        self.status, self.seekable = status, seekable
        super().__init__(address, f"org.mpris.MediaPlayer2.{name}", {})

    def answer(self, message, name, path):
        if name == "GetAll" and message.body[0] == PLAYER:
            return new_method_return(message, "a{sv}", ({
                "PlaybackStatus": ("s", self.status), "Metadata": ("a{sv}", self.about), "Rate": ("d", 1.0),
                "Position": ("x", self.now()), "CanSeek": ("b", self.seekable), "CanPlay": ("b", True),
                "CanGoNext": ("b", True), "CanGoPrevious": ("b", False)},))
        if name == "GetAll":
            return new_method_return(message, "a{sv}", ({"Identity": ("s", "Test player"), "DesktopEntry": ("s", self.entry)},))
        if name == "SetPosition":
            self.place, self.since = message.body[1], time.monotonic()
        if name == "PlayPause":
            self.place, self.since = self.now(), time.monotonic()
            self.set_status("Paused" if self.status == "Playing" else "Playing")
        return new_method_return(message)

    def now(self):
        return self.place + (int((time.monotonic() - self.since) * SECOND) if self.status == "Playing" else 0)

    def set_status(self, status):
        self.status = status
        self.bus.send(new_signal(DBusAddress(PATH, interface="org.freedesktop.DBus.Properties"), "PropertiesChanged",
                                 "sa{sv}as", (PLAYER, {"PlaybackStatus": ("s", status)}, [])))


@pytest.fixture
def desk(tmp_path):
    icons = tmp_path / "share/icons/Test"
    (icons / "apps").mkdir(parents=True)
    (icons / "index.theme").write_text("[Icon Theme]\nName=Test\nDirectories=apps\n[apps]\nSize=28\nType=Scalable\n"
                                       "MinSize=8\nMaxSize=512\n", encoding="utf-8")
    (icons / "apps/red.svg").write_text('<svg xmlns="http://www.w3.org/2000/svg" width="28" height="28">'
                                        f'<rect width="28" height="28" fill="#{RED}"/></svg>', encoding="utf-8")
    (tmp_path / "nexo").mkdir()
    (tmp_path / "nexo/taskbar.conf").write_text("", encoding="utf-8")
    (tmp_path / "nexo/settings.conf").write_text("taskbar-floats=no\n", encoding="utf-8")
    d = Desktop(tmp_path, env={"XDG_DATA_HOME": str(tmp_path / "share"), "XDG_DATA_DIRS": "/nonexistent",
                               "NTK_ICON_THEME": "Test", "NTK_RELIEF_THEME": "dark"})
    d.players = []
    yield d
    d.close()
    for p in d.players:
        p.close()


def play(d, **kwargs):
    d.players.append(Player(d.env["DBUS_SESSION_BUS_ADDRESS"], **kwargs))
    return d.players[-1]


def icon(d):
    """Where its picture begins on the bar; None if it isn't there."""
    found = [x for x in range(60, SCREEN[0], 4) if d.pixels(x, MIDDLE, 1, 1) == {RED}]
    return found[0] if found else None


def button(d):
    left = wait_for(lambda: icon(d), "the player on the bar")
    d.settled_pixels(left, TOP, 20, 10)
    return icon(d)


def wound(player):
    return [body[1] / SECOND for _, body in player.called("SetPosition")]


def test_comes_and_goes(desk):
    player = play(desk, status="Stopped")
    desk.start_taskbar()
    time.sleep(0.3)
    assert icon(desk) is None, "nothing plays"
    player.set_status("Playing")
    button(desk)
    player.close()
    player.bus.close()
    wait_for(lambda: icon(desk) is None, "it goes with its program")
    play(desk, name="other")
    button(desk)


def test_winds_on_the_bar(desk):
    desk.start_taskbar()
    player = play(desk)
    left = button(desk)
    desk.click(left + 10, MIDDLE, 4)
    wait_for(lambda: wound(player), "forward by the wheel")
    assert 55 <= wound(player)[0] < 65
    desk.move(left + 10, MIDDLE)
    desk.press_button(True)
    for x in range(left + 10, left + 400, 20):
        desk.move(x, MIDDLE)
    desk.press_button(False)
    wait_for(lambda: len(wound(player)) == 2, "wound by drawing")
    assert wound(player)[1] == 200, "to its end, and no further"
    time.sleep(0.2)
    assert len(wound(player)) == 2, "only where it is let go"
    assert not player.called("PlayPause")


@pytest.mark.parametrize("kwargs", [{"length": 0}, {"seekable": False}])
def test_what_cannot_be_wound(desk, kwargs):
    desk.start_taskbar()
    player = play(desk, **kwargs)
    left = button(desk)
    desk.click(left + 10, MIDDLE, 4)
    time.sleep(0.3)
    assert not player.called("SetPosition") and not player.called("Seek")


def test_piece_without_a_good_name(desk):
    """Then it can only be told how far to go."""
    desk.start_taskbar()
    player = play(desk, track="spotify:track:1")
    desk.click(button(desk) + 10, MIDDLE, 5)
    body = wait_for(lambda: player.called("Seek"), "back by the wheel")[0][1]
    assert -5.1 <= body[0] / SECOND <= -4.9


def test_window(desk, tmp_path):
    cover = tmp_path / "a cover"  # what it is, its name doesn't say
    png(cover, [["0000ff"] * 96] * 96)
    desk.start_taskbar()
    player = play(desk, cover=f"file://{str(cover).replace(' ', '%20')}")
    left = button(desk)
    desk.click(left + 10, MIDDLE)
    blue = wait_for(lambda: [(x, y) for x in range(0, SCREEN[0], 40) for y in range(TOP - 400, TOP, 40)
                             if desk.pixels(x, y, 1, 1) == {"0000ff"}], "the cover")[0]
    x, y = blue
    while desk.pixels(x - 1, blue[1], 1, 1) == {"0000ff"}:
        x -= 1
    while desk.pixels(blue[0], y - 1, 1, 1) == {"0000ff"}:
        y -= 1
    x, y = x - 16, y - 16  # the window
    keys = y + 16 + 96 + 8 + 24 + 11 + 20
    desk.click(x + 180, keys)
    wait_for(lambda: player.status == "Paused", "a pause")
    desk.click(x + 180 + 48, keys)
    wait_for(lambda: player.called("Next"), "the next one")
    desk.click(x + 180 - 48, keys)
    time.sleep(0.2)
    assert not player.called("Previous"), "there is none"
    desk.click(x + 180, y + 16 + 96 + 8 + 12)
    wait_for(lambda: wound(player), "wound")
    assert 90 < wound(player)[-1] < 110, "to the middle"
    desk.click(x + 60, y + 60)
    wait_for(lambda: player.called("Raise"), "its own window")


def test_switched_off(desk):
    desk.start_settings()
    desk.start_taskbar()
    play(desk)
    button(desk)
    desk.setting("TaskbarMusic", ("b", False))
    wait_for(lambda: icon(desk) is None, "gone by the setting")


def test_standing_bar(desk):
    desk.start_settings()
    desk.setting("TaskbarEdge", ("s", "left"))
    desk.program = desk.start([os.environ["NEXO_TASKBAR"]])
    player = play(desk)
    at = wait_for(lambda: [y for y in range(0, SCREEN[1], 4) if desk.pixels(24, y, 1, 1) == {RED}], "the player")[0]
    desk.click(24, at + 4, 4)
    wait_for(lambda: wound(player), "forward by the wheel")


def test_title_without_end(desk):
    """A web page can give any; the taskbar goes on."""
    desk.start_taskbar()
    play(desk, title="ż" * 1_000_000)
    button(desk)
    desk.keys("Super_L", "a")
    wait_for(lambda: desk.pixels(SCREEN[0] - 12, TOP - 32, 1, 1) != {"000000"}, "the quick settings")

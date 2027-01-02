# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The settings from the top edge of the screen, with a controller or the arrow keys."""

import os
import stat
import subprocess
import sys
import time

import pytest
from conftest import SCREEN, TIMEOUT, wait_for
from test_music import Player, wound
from test_pads import PAD, Pads
from Xlib import X, Xatom, error

GROUND = "010101"  # of the theme for OLED screens


@pytest.fixture
def desk(tmp_path):
    programs = tmp_path / "bin"
    programs.mkdir()
    starter = programs / "nexo-settings"  # nexo-pads finds it by its name
    starter.write_text(f'#!/bin/sh\nexec "{os.environ["NEXO_SETTINGS"]}" "$@"\n', encoding="utf-8")
    starter.chmod(starter.stat().st_mode | stat.S_IXUSR)
    lock = programs / "nexo-lock"
    lock.write_text(f'#!/bin/sh\ntouch "{tmp_path}/locked"\n', encoding="utf-8")
    lock.chmod(lock.stat().st_mode | stat.S_IXUSR)
    d = Pads(tmp_path, env={"PATH": f"{programs}:{os.environ['PATH']}", "NTK_RELIEF_THEME": "oled"})
    d.env.setdefault("NDE_PADS_SCRIPT", os.devnull)  # not the controllers of this computer
    d.players = []
    try:
        yield d
    finally:
        d.close()
        for player in d.players:
            player.close()


def overlay(d):
    """Its window; None when it isn't there, or not at its place yet."""
    for i in d.prop(d.root, "_NET_CLIENT_LIST") or []:
        w = d.dpy.create_resource_object("window", i)
        try:
            if "nexo-settings" in (w.get_wm_class() or ()) and w.get_geometry().width == SCREEN[0]:
                return w if w.translate_coords(d.root, 0, 0).y == 0 else None
        except error.XError:
            pass  # it has just gone
    return None


def open_it(d, *options):
    d.program = d.start([os.environ["NEXO_SETTINGS"], "--overlay", *options])
    wait_for(lambda: overlay(d), "the overlay")
    wait_for(lambda: d.active() == overlay(d).id, "it has the keyboard")
    d.settled_pixels(0, 60, SCREEN[0], 300)


def kind(d, number):
    """Settings, functions and the rest, with the keys of the triggers."""
    for _ in range(number):
        d.keys("Control_L", "Next")
        time.sleep(0.4)


def test_comes_and_goes(desk):
    open_it(desk)
    assert overlay(desk).get_geometry().height < SCREEN[1] * 0.75, "the game behind it is still seen"
    assert desk.pixels(5, 5, 1, 1) == {GROUND}
    desk.keys("Escape")
    assert desk.program.wait(TIMEOUT) == 0


def test_over_a_game(desk):
    """It is above a window that has the whole screen, which gets the keyboard back."""
    game = desk.root.create_window(0, 0, *SCREEN, 0, X.CopyFromParent, background_pixel=0x4080C0)
    state = desk.dpy.intern_atom("_NET_WM_STATE")
    game.change_property(state, Xatom.ATOM, 32, [desk.dpy.intern_atom("_NET_WM_STATE_FULLSCREEN")])
    game.map()
    wait_for(lambda: desk.active() == game.id, "the game")
    open_it(desk)
    assert desk.pixels(5, 5, 1, 1) == {GROUND}
    assert desk.pixels(5, SCREEN[1] - 5, 1, 1) == {"4080c0"}
    desk.keys("Escape")
    wait_for(lambda: desk.active() == game.id, "the game again")
    assert desk.pixels(5, 5, 1, 1) == {"4080c0"}


def test_dialog_above_it(desk):
    """One that it opens is in front, and can be answered with the same keys."""
    desk.start_settings()
    open_it(desk)
    desk.keys("Next")  # the page Controllers
    time.sleep(0.4)
    for _ in range(3):
        desk.keys("Down")
    desk.keys("space")  # nexo-pads doesn't run
    wait_for(lambda: desk.active() != overlay(desk).id, "the message")
    desk.settled_pixels(0, 0, *SCREEN)
    stacked = desk.prop(desk.root, "_NET_CLIENT_LIST_STACKING")
    assert stacked.index(desk.active()) > stacked.index(overlay(desk).id)
    desk.keys("space")
    wait_for(lambda: desk.active() == overlay(desk).id, "the overlay again")


def test_switches_with_the_arrows(desk):
    """Down from the ribbon to the page, a switch, and up again to the next page."""
    desk.start_settings()
    open_it(desk)
    desk.keys("Down")
    desk.keys("space")
    wait_for(lambda: desk.setting("NightLight") is True, "the first switch")
    desk.keys("Down")
    desk.keys("space")
    wait_for(lambda: desk.setting("DoNotDisturb") is True, "the second one")
    time.sleep(0.2)
    for _ in range(3):
        desk.keys("Up")
    before = desk.settled_pixels(300, 170, 600, 200)
    desk.keys("Right")
    wait_for(lambda: desk.pixels(300, 170, 600, 200) != before, "the next page")
    assert desk.setting("NightLight") is True


def test_music(desk):
    desk.start_settings()
    player = Player(desk.env["DBUS_SESSION_BUS_ADDRESS"])
    desk.players.append(player)
    open_it(desk)
    kind(desk, 1)
    desk.keys("Down")
    desk.keys("Right")
    wait_for(lambda: wound(player), "it winds")
    assert 50 < wound(player)[-1] < 65, wound(player)
    desk.keys("Down")
    desk.keys("space")
    wait_for(lambda: player.called("PlayPause") or player.called("Next"), "a key")


def test_program_without_music(desk):
    """Music switched off, the first of the functions are the programs: their kinds, and then those of one."""
    desk.start_settings()
    desk.setting("OverlayMusic", ("b", False))
    applications = desk.tmp_path / "data" / "applications"
    applications.mkdir(parents=True)
    for name, category in (("chess", "Game"), ("write", "Office")):
        (applications / f"{name}.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName={name}\nCategories={category};\nExec=touch {desk.tmp_path}/{name}\n", encoding="utf-8")
    desk.env.update(XDG_DATA_HOME=str(desk.tmp_path / "data"), XDG_DATA_DIRS=str(desk.tmp_path / "none"))
    open_it(desk)
    kind(desk, 1)
    for key in ("Down", "Right", "space"):  # games, office
        desk.keys(key)
    time.sleep(0.5)
    for key in ("Down", "space"):  # past the way back
        desk.keys(key)
    wait_for((desk.tmp_path / "write").exists, "the program")
    assert desk.program.wait(TIMEOUT) == 0, "the overlay isn't in its way"
    assert not (desk.tmp_path / "chess").exists()


def test_kinds_with_the_arrows(desk):
    """They are left of the first page, and each keeps the page that was open."""
    desk.start_settings()
    open_it(desk)
    place = (400, 170, 600, 250)
    quick = desk.settled_pixels(*place) and desk.root.get_image(*place, X.ZPixmap, 0xFFFFFFFF).data

    def shown():
        desk.settled_pixels(*place)
        return desk.root.get_image(*place, X.ZPixmap, 0xFFFFFFFF).data
    desk.keys("Left")
    desk.keys("Down")
    assert shown() != quick, "the functions"
    desk.keys("Up")
    assert shown() == quick, "the settings again"
    desk.keys("Right")
    desk.keys("Right")
    assert shown() != quick, "the next page"


def test_open_windows(desk):
    """One of them comes to the front, and the overlay goes."""
    first, second = (desk.window(name) for name in ("one", "two"))
    wait_for(lambda: desk.active() == second.id, "the second one")
    desk.start_settings()
    open_it(desk)
    kind(desk, 1)
    for _ in range(2):  # music, programs, windows
        desk.keys("Next")
        time.sleep(0.4)
    for key in ("Down", "Down", "Down", "space"):  # the workspaces, the window in use, the other one
        desk.keys(key)
    wait_for(lambda: desk.active() == first.id, "the first one")
    assert desk.program.wait(TIMEOUT) == 0


def test_picture_of_the_screen(desk):
    """Without the overlay in it."""
    asked = desk.tmp_path / "asked"
    program = desk.tmp_path / "bin" / "nexo-screenshot"
    program.write_text(f'#!/bin/sh\necho "$@" > "{asked}"\n', encoding="utf-8")
    program.chmod(program.stat().st_mode | stat.S_IXUSR)
    open_it(desk)
    kind(desk, 1)
    for _ in range(3):
        desk.keys("Next")
        time.sleep(0.4)
    desk.keys("Down")
    desk.keys("space")
    wait_for(asked.exists, "the program for it")
    assert desk.program.wait(TIMEOUT) == 0
    assert asked.read_text(encoding="utf-8").split() == ["--screen", "--delay=1"]


def test_log_out_asks(desk):
    """Ends the session, but only after an answer. The session is a program of the test."""
    ended = desk.tmp_path / "ended"
    session = desk.tmp_path / "session.py"
    session.write_text(
        "import os, pathlib, signal, subprocess, sys\n"
        f"signal.signal(signal.SIGTERM, lambda *_: (pathlib.Path({str(ended)!r}).touch(), sys.exit()))\n"
        "os.environ['NEXO_SESSION_PID'] = str(os.getpid())\n"
        "subprocess.run(sys.argv[1:])\n", encoding="utf-8")
    desk.program = desk.start([sys.executable, str(session), os.environ["NEXO_SETTINGS"], "--overlay"])
    wait_for(lambda: overlay(desk), "the overlay")
    desk.settled_pixels(0, 60, SCREEN[0], 300)
    kind(desk, 2)
    for _ in range(9):  # performance, about, the way out; there are no more
        desk.keys("Next")
        time.sleep(0.2)
    for _ in range(8):  # more than there are: the last of it is to log out
        desk.keys("Down")
    before = desk.settled_pixels(300, 170, 600, 200)
    desk.keys("space")
    wait_for(lambda: desk.pixels(300, 170, 600, 200) != before, "the question")
    time.sleep(0.3)
    assert not ended.exists()
    desk.keys("Right")  # from "Cancel"
    desk.keys("space")
    wait_for(ended.exists, "the end")
    assert desk.program.wait(TIMEOUT) == 0


def test_with_a_controller(desk):
    """Home held down brings it, its keys go through it, and Home sends it away."""
    desk.start_settings()
    desk.start_pads()
    desk.tell(f"press {PAD} home")
    time.sleep(1)
    assert not overlay(desk)
    wait_for(lambda: overlay(desk), "the overlay after some time")
    desk.tell(f"release {PAD} home")
    wait_for(lambda: desk.active() == overlay(desk).id, "it has the keyboard")
    desk.settled_pixels(0, 60, SCREEN[0], 300)
    desk.tell(f"move {PAD} ly 1", f"move {PAD} ly 0")
    desk.tap("south")
    wait_for(lambda: desk.setting("NightLight") is True, "the switch")
    place = (440, 325, 360, 45)  # the two keys; the frame of what has the keyboard is elsewhere afterwards
    quick = desk.settled_pixels(*place) and desk.pixels(*place)
    desk.tap("right-trigger")
    wait_for(lambda: desk.pixels(*place) != quick, "the functions")
    desk.tap("left-trigger")
    wait_for(lambda: desk.pixels(*place) == quick, "the settings again")
    desk.tap("north")
    wait_for(desk.keyboards, "the keyboard above it")
    desk.tap("east")
    wait_for(lambda: not desk.keyboards(), "only the keyboard goes")
    assert overlay(desk)
    desk.tap("home")
    wait_for(lambda: not overlay(desk), "it goes")
    subprocess.run([os.environ["NEXO_PADS"], "--overlay"], env=desk.env, check=True, timeout=TIMEOUT)
    wait_for(lambda: overlay(desk), "from the command line")

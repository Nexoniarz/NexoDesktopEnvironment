# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The screensaver: what it shows, and that whoever is back gets the screen at once."""

import os
import subprocess
import time

import pytest
from conftest import SCREEN, Desktop, wait_for

WHOLE = (0, 0, *SCREEN)
SCENES = ["ribbons", "bubbles", "stars", "fireworks", "tiles", "logo", "clock", "pictures", "black"]


@pytest.fixture
def desk(tmp_path):
    d = Desktop(tmp_path, env={"XDG_DATA_HOME": str(tmp_path / "data"), "XDG_DATA_DIRS": str(tmp_path / "usr/share"),
                               "XDG_CONFIG_DIRS": "/nonexistent"})
    yield d
    d.close()


def start(d, *options):
    """Over a window that is all red."""
    d.red = d.window("red")
    d.red.change_attributes(background_pixel=0xFF0000)
    d.red.configure(x=0, y=0, width=SCREEN[0], height=SCREEN[1])
    d.red.clear_area()
    wait_for(lambda: "ff0000" in d.pixels(300, 300, 50, 50), "the window")
    program = d.start([os.environ["NEXO_SCREENSAVER"], *options])
    wait_for(lambda: "ff0000" not in d.pixels(*WHOLE), "the screensaver")
    return program


@pytest.mark.parametrize("scene", SCENES)
def test_each_scene(desk, scene):
    program = start(desk, f"--style={scene}")
    time.sleep(0.4)
    first = desk.root.get_image(*WHOLE, 2, 0xFFFFFFFF).data
    time.sleep(0.5)
    moves = first != desk.root.get_image(*WHOLE, 2, 0xFFFFFFFF).data
    assert moves == (scene not in ("clock", "pictures", "black")) or scene == "clock"
    assert program.poll() is None
    desk.type_key("a")
    assert program.wait(5) == 0
    wait_for(lambda: "ff0000" in desk.pixels(300, 300, 50, 50), "the window again")


def test_the_mouse_ends_it(desk):
    desk.move(500, 400)
    program = start(desk, "--style=black")
    desk.move(503, 402)
    time.sleep(0.4)
    assert program.poll() is None, "a table that shakes isn't somebody"
    desk.move(560, 400)
    assert program.wait(5) == 0


def saver_program(folder, log):
    """It writes down the window that it gets, and stays."""
    folder.mkdir(parents=True)
    file = folder / "mine"
    file.write_text(f'#!/bin/sh\necho "$1 $2 $XSCREENSAVER_WINDOW $$" > "{log}"\nexec sleep 1000\n', encoding="utf-8")
    file.chmod(0o755)
    return file


@pytest.mark.parametrize("place", ["data/nexo/screensavers", "usr/libexec/xscreensaver"])
def test_programs_of_others(desk, tmp_path, place):
    log = tmp_path / "log"
    saver_program(tmp_path / place, log)
    config = tmp_path / "usr/share/xscreensaver/config"
    config.mkdir(parents=True)
    (config / "mine.xml").write_text('<screensaver name="mine" _label="Mine">', encoding="utf-8")
    name = "own:mine" if place.startswith("data") else "xscreensaver:mine"
    listed = subprocess.run([os.environ["NEXO_SCREENSAVER"], "--list"], env=desk.env, capture_output=True, text=True, check=True, timeout=10)
    assert name in [line.split("\t")[0] for line in listed.stdout.splitlines()]
    program = start(desk, f"--style={name}")
    wait_for(lambda: log.exists() and log.read_text(encoding="utf-8").strip(), "the program")
    option, window, same, process = log.read_text(encoding="utf-8").split()
    assert option == "-window-id" and window == same
    g = desk.dpy.create_resource_object("window", int(window)).get_geometry()
    assert (g.width, g.height) == SCREEN
    desk.click(200, 200)
    assert program.wait(5) == 0
    with pytest.raises(ProcessLookupError):
        os.kill(int(process), 0)


def test_the_setting(desk, tmp_path):
    (tmp_path / "nexo").mkdir(exist_ok=True)
    (tmp_path / "nexo/settings.conf").write_text("screensaver=\n", encoding="utf-8")
    assert subprocess.run([os.environ["NEXO_SCREENSAVER"]], env=desk.env, check=False, timeout=10).returncode == 0
    assert subprocess.run([os.environ["NEXO_SCREENSAVER"], "--what"], env=desk.env, check=False, timeout=10, stderr=subprocess.DEVNULL).returncode == 2

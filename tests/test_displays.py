# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""Several monitors, each with its own scale."""

import os
import shutil
import subprocess
from pathlib import Path

import pytest
from conftest import Desktop, colour_profile, wait_for
from Xlib import X, Xatom
from Xlib.ext import randr

pytestmark = pytest.mark.skipif(
    not (os.environ.get("NDE_MONITORS_DRIVER") and shutil.which("bwrap") and shutil.which("Xorg")),
    reason="needs Xorg, bwrap and the driver of tests/dummy-driver.nix")
MODE = "1024x768"


def xrandr(d, *arguments):
    return subprocess.run(["xrandr", *arguments], env=d.env, check=True, capture_output=True, text=True).stdout


@pytest.fixture
def desk(tmp_path, monkeypatch):
    """Two monitors side by side."""
    monkeypatch.setenv("NDE_TEST_XSERVER", str(Path(__file__).with_name("monitors_server.sh")))
    d = Desktop(tmp_path, screen=(1024, 768))
    try:
        xrandr(d, "--newmode", "small", "63.50", *"1024 1072 1176 1328 768 771 775 798".split())
        for name in ("DUMMY0", "DUMMY1"):
            xrandr(d, "--addmode", name, "small")
        xrandr(d, "--output", "DUMMY0", "--mode", "small", "--output", "DUMMY1", "--mode", "small",
               "--right-of", "DUMMY0")
        xrandr(d)  # looks again: the driver says that a monitor is there once it is lit
        d.daemon = d.start_settings()
        yield d
    finally:
        d.close()


def monitors(d):
    """Where each lit one is, and how much of the screen it shows."""
    d.dpy.sync()
    resources = randr.get_screen_resources(d.root)
    infos = [randr.get_crtc_info(d.root, crtc, resources.config_timestamp) for crtc in resources.crtcs]
    return [(i.x, i.y, i.width, i.height) for i in infos if i.mode]


def dots(d):
    text = d.root.get_full_text_property(Xatom.RESOURCE_MANAGER) or ""
    return next((line.split(":")[1].strip() for line in text.splitlines() if line.startswith("Xft.dpi:")), None)


def place(d, first, second, scales):
    """What the page in the settings writes."""
    rate = round(63.5e9 / (1328 * 798))
    d.setting("Displays", ("s", f"DUMMY0={MODE}@{rate}+{first}+0t0ps{scales[0]};"
                                f"DUMMY1={MODE}@{rate}+{second}+0t0s{scales[1]}"))


def test_a_scale_for_each(desk):
    assert monitors(desk) == [(0, 0, 1024, 768), (1024, 0, 1024, 768)]
    place(desk, 0, 1024, (200, 100))
    wait_for(lambda: monitors(desk) == [(0, 0, 1024, 768), (1024, 0, 2048, 1536)], "half as large on the second")
    assert dots(desk) == "192"
    place(desk, 0, 1024, (150, 150))
    wait_for(lambda: monitors(desk) == [(0, 0, 1024, 768), (1024, 0, 1024, 768)], "the same on both")
    assert dots(desk) == "144"
    place(desk, 0, 1024, (100, 100))
    wait_for(lambda: dots(desk) == "96", "as at the start")


def test_the_scale_is_there_after_a_new_login(desk):
    place(desk, 0, 1024, (125, 100))
    wait_for(lambda: dots(desk) == "120", "the scale")
    scaled = monitors(desk)
    assert scaled[1][2:] == (1280, 960)
    desk.daemon.terminate()
    assert desk.daemon.wait(5) == 0
    xrandr(desk, "--output", "DUMMY1", "--scale", "1")
    desk.root.delete_property(Xatom.RESOURCE_MANAGER)
    assert monitors(desk) != scaled
    desk.daemon = desk.start_settings()
    wait_for(lambda: monitors(desk) == scaled and dots(desk) == "120", "the same again")


def test_a_colour_profile_for_each(desk):
    profiles = [colour_profile("First", (1, 0.8, 0.6)), colour_profile("Second", (0.5, 0.6, 1))]
    for i, profile in enumerate(profiles):
        (desk.tmp_path / f"{i}.icc").write_bytes(profile)

    def told(name):
        value = desk.root.get_full_property(desk.dpy.intern_atom(name), X.AnyPropertyType)
        return bytes(value.value) if value else None

    def blue(crtc):
        return round(randr.get_crtc_gamma(desk.root, crtc).blue[-1] / 65535, 1)

    def lit():
        resources = randr.get_screen_resources(desk.root)
        return [c for c in resources.crtcs if randr.get_crtc_info(desk.root, c, resources.config_timestamp).mode]
    xrandr(desk, "--output", "DUMMY0", "--primary")
    desk.setting("ColourProfiles", ("s", f"DUMMY0={desk.tmp_path}/0.icc;DUMMY1={desk.tmp_path}/1.icc"))
    wait_for(lambda: told("_ICC_PROFILE") == profiles[0] and told("_ICC_PROFILE_1") == profiles[1], "both")
    assert [blue(c) for c in lit()] == [0.6, 1]
    assert subprocess.run(["xrandr", "--prop"], env=desk.env, capture_output=True, text=True).stdout.count("_ICC_PROFILE") == 2
    xrandr(desk, "--output", "DUMMY1", "--primary")  # the numbers of programs begin with the main one
    wait_for(lambda: told("_ICC_PROFILE") == profiles[1] and told("_ICC_PROFILE_1") == profiles[0], "changed places")
    desk.setting("ColourProfiles", ("s", f"DUMMY1={desk.tmp_path}/1.icc"))
    wait_for(lambda: told("_ICC_PROFILE_1") is None, "only one")
    assert told("_ICC_PROFILE") == profiles[1]


def test_programs_that_run_get_larger(desk):
    """The taskbar, which is drawn and placed by the toolkit."""
    desk.start_taskbar()
    desk.settled_pixels(0, 600, 1024, 168)  # it moves away from the edge after its first settings

    def room():
        return desk.screen[1] - desk.prop(desk.root, "_NET_WORKAREA")[3]
    before = room()
    place(desk, 0, 1024, (200, 200))
    wait_for(lambda: room() == 2 * before, "a taskbar twice as high")
    place(desk, 0, 1024, (100, 100))
    wait_for(lambda: room() == before, "as before")

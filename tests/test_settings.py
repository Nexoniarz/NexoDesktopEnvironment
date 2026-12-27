# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
"""nexo-settingsd: the settings on the bus, night light and do not disturb."""

import signal

import pytest
from conftest import Desktop, wait_for
from Xlib.ext import randr


@pytest.fixture
def desk(tmp_path):
    d = Desktop(tmp_path)
    d.daemon = d.start_settings()
    yield d
    d.close()


def light(d):
    """The brightest red, green and blue of the screen, from 0 to 1."""
    crtc = randr.get_screen_resources(d.root).crtcs[0]
    gamma = randr.get_crtc_gamma(d.root, crtc)
    return tuple(round(ramp[-1] / 65535, 2) for ramp in (gamma.red, gamma.green, gamma.blue))


def set_light(d, red, green, blue):
    crtc = randr.get_screen_resources(d.root).crtcs[0]
    size = randr.get_crtc_gamma_size(d.root, crtc).size
    ramps = [[int(i * 65535 * part / (size - 1)) for i in range(size)]
             for part in (red, green, blue)]
    randr.set_crtc_gamma(d.root, crtc, size, *ramps)
    d.dpy.sync()


def test_values_and_their_limits(desk):
    assert desk.setting("NightLight") is False
    assert desk.setting("NightLightTemperature") == 4000
    assert desk.setting("NightLight", ("b", True))
    assert desk.setting("NightLight") is True
    for name, value in (("NightLight", ("u", 1)), ("NightLight", ("s", "yes")),
                        ("NightLightTemperature", ("u", 100)), ("None", ("b", True))):
        assert desk.setting(name, value) is None, f"{name}={value} has to be refused"
    assert desk.setting("None") is None
    conf = (desk.tmp_path / "nexo/settings.conf").read_text(encoding="utf-8")
    assert "night-light=yes\n" in conf


def test_night_light(desk):
    set_light(desk, 1, 0.9, 0.8)  # a calibration
    desk.setting("NightLight", ("b", True))
    wait_for(lambda: light(desk)[2] < 0.6, "warm light")
    red, green, blue = light(desk)
    assert red == 1 and blue < green < 0.8
    desk.setting("NightLightTemperature", ("u", 2500))
    wait_for(lambda: light(desk)[2] < blue - 0.1, "warmer light")
    desk.setting("NightLight", ("b", False))
    wait_for(lambda: light(desk) == (1, 0.9, 0.8), "the calibration again")


def test_night_light_ends_with_the_program(desk):
    desk.setting("NightLight", ("b", True))
    wait_for(lambda: light(desk)[2] < 0.7, "warm light")
    desk.daemon.terminate()
    assert desk.daemon.wait(5) == 0
    wait_for(lambda: light(desk) == (1, 1, 1), "daylight")
    desk.daemon = desk.start_settings()  # it was saved
    wait_for(lambda: light(desk)[2] < 0.7, "warm light")


def test_light_isnt_warmed_twice_after_a_crash(desk):
    desk.setting("NightLight", ("b", True))
    wait_for(lambda: light(desk)[2] < 0.7, "warm light")
    warm = light(desk)
    desk.daemon.send_signal(signal.SIGKILL)
    desk.daemon.wait(5)
    desk.daemon = desk.start_settings()
    assert light(desk) == warm
    desk.setting("NightLight", ("b", False))
    wait_for(lambda: light(desk) == (1, 1, 1), "daylight")


def test_do_not_disturb(desk):
    desk.setting("DoNotDisturb", ("b", True))
    desk.start_notify()
    first = desk.notify("Quiet")
    desk.notify("Loud", hints={"urgency": ("y", 2)})
    wait_for(lambda: len(desk.popups()) == 1, "only the critical one")
    desk.setting("DoNotDisturb", ("b", False))
    wait_for(lambda: len(desk.popups()) == 2, "the one that waited")
    desk.setting("DoNotDisturb", ("b", True))
    desk.call("CloseNotification", "u", (first,))
    wait_for(lambda: len(desk.popups()) == 1, "it closed")
    desk.notify("Quiet again")
    desk.daemon.terminate()  # nobody says that it has to be quiet any more
    wait_for(lambda: len(desk.popups()) == 2, "the one that waited")


def test_only_one_runs(desk):
    second = desk.start([desk.daemon.args[0]])
    assert second.wait(5) == 1
    assert desk.setting("NightLight") is False

# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""nexo-settingsd: the settings on the bus, night light and do not disturb."""

import signal
import subprocess
import shutil

import pytest
from conftest import Desktop, colour_profile, wait_for
from jeepney import DBusAddress, MessageType, new_method_call
from jeepney.io.blocking import open_dbus_connection
from Xlib import X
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


def xinput(d, *command):
    return subprocess.run(["xinput", *command], env=d.env, check=True, capture_output=True, text=True,
                          timeout=5).stdout


def property_of(d, name):
    line = next(x for x in xinput(d, "list-props", MOUSE).splitlines() if name in x)
    return line.rsplit(":", 1)[1].strip()


MOUSE = "Virtual core XTEST pointer"  # the one there is without hardware


def test_mouse(desk):
    """With the properties that libinput gives to real ones."""
    xinput(desk, "set-prop", MOUSE, "--type=int", "--format=8", "libinput Natural Scrolling Enabled", "0")
    xinput(desk, "set-prop", MOUSE, "--type=int", "--format=8", "libinput Accel Profile Enabled", "1", "0", "0")
    xinput(desk, "set-prop", MOUSE, "--type=float", "libinput Accel Speed", "0.25")
    desk.setting("MouseNaturalScrolling", ("b", True))
    wait_for(lambda: property_of(desk, "Natural Scrolling") == "1", "the other direction")
    assert property_of(desk, "Accel Speed").startswith("0.25"), "nobody has changed this"
    desk.setting("MouseSpeed", ("u", 50))
    wait_for(lambda: property_of(desk, "Accel Speed").startswith("-0.5"), "a slower mouse")
    desk.setting("MouseAcceleration", ("b", False))
    wait_for(lambda: property_of(desk, "Accel Profile") == "0, 1, 0", "a flat one")
    desk.setting("MouseNaturalScrolling", ("b", False))
    wait_for(lambda: property_of(desk, "Natural Scrolling") == "0", "and back")


def test_keyboard(desk):
    def query():
        return subprocess.run(["setxkbmap", "-query"], env=desk.env, check=True, capture_output=True, text=True,
                              timeout=5).stdout
    for wrong in ("pl;id", "$(id)", "pl us", "../x"):
        assert desk.setting("KeyboardLayout", ("s", wrong)) is None, wrong
    desk.setting("KeyboardLayout", ("s", "pl"))
    wait_for(lambda: "pl" in query().split("layout:")[-1].split()[:1], "the Polish layout")
    desk.setting("KeyRepeatDelay", ("u", 200))
    said = lambda: subprocess.run(["xset", "q"], env=desk.env, capture_output=True, text=True, check=False, timeout=5).stdout
    if shutil.which("xset"):
        wait_for(lambda: "delay:  200" in said(), "a shorter wait")


def size(d):
    g = d.root.get_geometry()
    return g.width, g.height


def xrandr(d, *command):
    return subprocess.run(["xrandr", *command], env=d.env, check=True, capture_output=True, text=True,
                          timeout=5).stdout


def told_profile(d, name="_ICC_PROFILE"):
    """What programs are told about the colours of a monitor."""
    d.dpy.sync()
    value = d.root.get_full_property(d.dpy.intern_atom(name), X.AnyPropertyType)
    return bytes(value.value) if value else None


def monitor_name(d):
    return next(line.split()[0] for line in xrandr(d).splitlines() if " connected" in line)


def test_colour_profile(desk):
    """Its calibration is loaded, under the night light, and programs find it."""
    set_light(desk, 0.9, 0.9, 0.9)  # by some other program
    profile = colour_profile("Measured", (1, 0.8, 0.6))
    file = desk.tmp_path / "a b.icc"
    file.write_bytes(profile)
    text = f"{monitor_name(desk)}={file}".replace(" ", "%20")
    assert desk.setting("ColourProfiles", ("s", text))
    wait_for(lambda: light(desk) == (1, 0.8, 0.6), "the calibration")
    wait_for(lambda: told_profile(desk) == profile, "programs know it")
    desk.setting("NightLight", ("b", True))
    wait_for(lambda: light(desk)[2] < 0.4, "warm light")
    red, green, blue = light(desk)
    assert red == 1 and green < 0.7 and blue > 0, "both together"
    desk.setting("NightLight", ("b", False))
    wait_for(lambda: light(desk) == (1, 0.8, 0.6), "only the calibration")
    desk.setting("ColourProfiles", ("s", ""))
    wait_for(lambda: light(desk) == (0.9, 0.9, 0.9), "as it was before")
    wait_for(lambda: told_profile(desk) is None, "no profile")


def test_colour_profile_in_the_next_session(desk):
    file = desk.tmp_path / "one.icc"
    file.write_bytes(colour_profile("One", (1, 0.8, 0.6)))
    desk.setting("ColourProfiles", ("s", f"{monitor_name(desk)}={file}"))
    wait_for(lambda: light(desk) == (1, 0.8, 0.6), "the calibration")
    desk.daemon.terminate()
    assert desk.daemon.wait(5) == 0
    assert light(desk) == (1, 1, 1) and told_profile(desk) is None, "the light of the X server"
    desk.daemon = desk.start_settings()
    wait_for(lambda: light(desk) == (1, 0.8, 0.6), "again")
    # After a crash its light is still there: that isn't what to go back to.
    desk.daemon.kill()
    desk.daemon.wait(5)
    desk.daemon = desk.start_settings()
    wait_for(lambda: light(desk) == (1, 0.8, 0.6), "still")
    desk.setting("ColourProfiles", ("s", ""))
    wait_for(lambda: light(desk) == (1, 1, 1), "nothing left of it")


def test_colour_profiles_that_cannot_be_used(desk):
    name = monitor_name(desk)
    damaged = desk.tmp_path / "damaged.icc"
    damaged.write_bytes(colour_profile("Damaged", (1, 0.8, 0.6))[:-3])
    dark = desk.tmp_path / "dark.icc"
    dark.write_bytes(colour_profile("Dark", (0, 0, 0)))
    before = light(desk)
    for wrong in (f"{name}={damaged}", f"{name}={dark}", f"{name}=/nowhere.icc", f"{name}=/dev/zero", f"other={damaged}"):
        desk.setting("ColourProfiles", ("s", wrong))
        assert desk.setting("NightLight") is False  # answered after the one before
        assert light(desk) == before and told_profile(desk) is None, wrong


def test_displays(desk):
    """Another resolution, now and in the next session."""
    before = size(desk)
    name = next(line.split()[0] for line in xrandr(desk).splitlines() if " connected" in line)
    # The server without a screen has only one; 63.5 MHz over all dots of a picture.
    xrandr(desk, "--newmode", "small", "63.50", *"1024 1072 1176 1328 768 771 775 798".split())
    xrandr(desk, "--addmode", name, "small")
    wanted = f"{name}=1024x768@{round(63.5e9 / (1328 * 798))}+0+0t0p"
    for wrong in ("$(id)", "a b", "a=off\n"):
        assert desk.setting("Displays", ("s", wrong)) is None, wrong
    desk.setting("Displays", ("s", "other-1=off"))
    desk.setting("NightLight", ("b", True))  # answered after the one before
    assert size(desk) == before, "that was about another monitor"
    desk.setting("Displays", ("s", wanted))
    wait_for(lambda: size(desk) == (1024, 768), "another resolution")
    desk.daemon.terminate()
    assert desk.daemon.wait(5) == 0
    xrandr(desk, "--output", name, "--mode", f"{before[0]}x{before[1]}")
    wait_for(lambda: size(desk) == before, "as at the start of a session")
    desk.daemon = desk.start_settings()
    wait_for(lambda: size(desk) == (1024, 768), "the same again")


def saver(d):
    """After how many seconds the screen goes dark."""
    d.dpy.sync()
    return d.dpy.get_screen_saver().timeout


def idle(d):
    return d.root.screensaver_query_info().idle / 1000


def call_saver(bus, method, signature=None, body=()):
    address = DBusAddress("/org/freedesktop/ScreenSaver", "org.freedesktop.ScreenSaver", "org.freedesktop.ScreenSaver")
    return bus.send_and_get_reply(new_method_call(address, method, signature, body), timeout=5)


def test_dark_screen(tmp_path):
    d = Desktop(tmp_path)
    try:
        d.dpy.set_screen_saver(77, 5, 1, 1)
        d.dpy.sync()
        program = d.start_settings()
        wait_for(lambda: saver(d) == 600, "ten minutes")
        d.setting("ScreenOffAfter", ("u", 0))
        wait_for(lambda: saver(d) == 0, "never")
        d.setting("ScreenOffAfter", ("u", 240))
        wait_for(lambda: saver(d) == 240 * 60, "four hours")
        program.terminate()
        program.wait(5)
        wait_for(lambda: saver(d) == 77, "as it was")  # the server may hear us before its last words
    finally:
        d.close()


def test_films_keep_the_screen_on(desk):
    film, other = (open_dbus_connection(desk.env["DBUS_SESSION_BUS_ADDRESS"]) for _ in range(2))
    failed = MessageType.error
    try:
        desk.click(5, 5)
        wait_for(lambda: idle(desk) > 1.2, "nobody is there")
        number = call_saver(film, "Inhibit", "ss", ("player", "a film")).body[0]
        wait_for(lambda: idle(desk) < 1, "awake")
        assert call_saver(other, "UnInhibit", "u", (number,)).header.message_type == failed, "only its own"
        assert call_saver(film, "Inhibit", "s", ("player",)).header.message_type == failed
        assert call_saver(film, "UnInhibit", "u", (number,)).header.message_type == MessageType.method_return
        assert call_saver(film, "UnInhibit", "u", (number,)).header.message_type == failed, "once"
    finally:
        film.close()
        other.close()

# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""Controllers as a mouse, and the keyboard on the screen. No device is made for it: the
whole computer would see one. The programs read what controllers do from a file."""

import os
import subprocess
import time

import pytest
from conftest import SCREEN, TIMEOUT, Desktop, wait_for
from Xlib import XK, X, error
from Xlib.ext import screensaver, xtest

PAD = "aa:bb:cc"


class Pads(Desktop):
    def start_pads(self, name="Xbox Wireless Controller", kind="xbox"):
        self.script = self.tmp_path / "script"
        self.script.touch()
        self.env["NDE_PADS_SCRIPT"] = str(self.script)
        self.program = self.start([os.environ["NEXO_PADS"]])
        wait_for(lambda: self.dpy.get_selection_owner(self.dpy.intern_atom("_NEXO_PADS")), "nexo-pads")
        self.tell(f"pad {PAD} {kind} {name}")

    def tell(self, *lines):
        with open(self.script, "a", encoding="utf-8") as script:
            script.write("".join(line + "\n" for line in lines))

    def tap(self, key):
        self.tell(f"press {PAD} {key}", f"release {PAD} {key}")

    def be_a_mouse(self):
        """Home twice; it says so in a notification."""
        self.tap("home")
        self.tap("home")

    def pointer(self):
        at = self.root.query_pointer()
        return at.root_x, at.root_y

    def make_window(self):
        """One that gets the keyboard and the mouse."""
        window = self.root.create_window(0, 0, *SCREEN, 0, X.CopyFromParent, background_pixel=0x204060, override_redirect=True,
                                         event_mask=X.KeyPressMask | X.ButtonPressMask | X.ButtonReleaseMask)
        window.map()
        window.set_input_focus(X.RevertToParent, X.CurrentTime)
        self.dpy.sync()
        return window

    def heard(self):
        """What came to that window: letters, and buttons as numbers."""
        self.dpy.sync()
        out = []
        for _ in range(self.dpy.pending_events()):
            event = self.dpy.next_event()
            if event.type == X.KeyPress:
                level = (1 if event.state & X.ShiftMask else 0) + (4 if event.state & X.Mod5Mask else 0)
                symbol = self.dpy.keycode_to_keysym(event.detail, level)
                out.append(XK.keysym_to_string(symbol) or hex(symbol))
            elif event.type == X.ButtonPress:
                out.append(event.detail)
        return out

    def keyboards(self):
        out = []
        for child in self.root.query_tree().children:
            for window in (child, *child.query_tree().children):
                try:
                    name = window.get_wm_class()
                    if name and "nexo-keyboard" in name and window.get_attributes().map_state == X.IsViewable:
                        out.append(window)
                except error.BadWindow:
                    pass  # it has just gone
        return out


@pytest.fixture
def pads(tmp_path):
    out = Pads(tmp_path)
    try:
        out.start_notify()
        out.start_pads()
        yield out
    finally:
        out.end_all()


def test_as_a_mouse(pads):
    pads.make_window()
    xtest.fake_input(pads.dpy, X.MotionNotify, x=300, y=300)
    pads.dpy.sync()
    pads.tell(f"move {PAD} lx 1")
    pads.tap("south")
    time.sleep(0.2)
    assert pads.pointer() == (300, 300) and not pads.heard(), "games have it until somebody wants a mouse"
    pads.tell(f"move {PAD} lx 0")
    pads.be_a_mouse()
    time.sleep(0.1)
    pads.tell(f"move {PAD} lx 1")
    wait_for(lambda: pads.pointer()[0] > 500, "the pointer to go right")
    assert pads.pointer()[1] == 300
    pads.tell(f"move {PAD} lx 0")
    time.sleep(0.1)
    at = pads.pointer()
    time.sleep(0.1)
    assert pads.pointer() == at, "it stays where it is then"
    pads.tap("south")
    pads.tap("east")
    wait_for(lambda: [1, 3] == pads.heard()[:2], "a click with each button")
    pads.tell(f"move {PAD} ry 1")
    wait_for(lambda: 5 in pads.heard(), "the wheel")
    pads.tell(f"move {PAD} ry 0")
    pads.tap("down")
    wait_for(lambda: hex(XK.XK_Down) in pads.heard(), "an arrow")
    pads.be_a_mouse()
    time.sleep(0.2)
    pads.heard()
    pads.tap("south")
    time.sleep(0.2)
    assert not pads.heard(), "for games again"


def test_profile_of_a_controller(pads):
    """Another profile for this one, and a program on a key."""
    window = pads.make_window()
    (pads.tmp_path / "nexo" / "pads.conf").write_text(
        "profile=Mine\nsouth=right-click\neast=keys:Shift+b\n"
        f"north=run:touch {pads.tmp_path}/started\npad={PAD}\nuses=Mine\nmouse-at-once=yes\n", encoding="utf-8")
    subprocess.run([os.environ["NEXO_PADS"], "--reload"], env=pads.env, check=True, timeout=TIMEOUT)
    pads.tell(f"gone {PAD}", f"pad {PAD} xbox One")
    time.sleep(0.2)
    window.set_input_focus(X.RevertToParent, X.CurrentTime)
    pads.dpy.sync()
    for key in ("south", "east", "north"):
        pads.tap(key)
    wait_for((pads.tmp_path / "started").exists, "the program")
    heard = pads.heard()
    assert heard[0] == 3 and heard[-1] == "B", heard


def test_locked(pads):
    """On a locked screen a controller starts nothing."""
    (pads.tmp_path / "nexo" / "pads.conf").write_text(
        f"profile=Mine\nsouth=click\nnorth=run:touch {pads.tmp_path}/started\n", encoding="utf-8")
    subprocess.run([os.environ["NEXO_PADS"], "--reload"], env=pads.env, check=True, timeout=TIMEOUT)
    pads.be_a_mouse()
    pads.make_window()
    owner = pads.root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)  # of the lock, which ends with it
    lock = pads.dpy.intern_atom("_NEXO_LOCK_S0")
    owner.set_selection_owner(lock, X.CurrentTime)
    pads.dpy.sync()
    time.sleep(0.2)
    pads.tap("north")
    pads.tap("south")
    wait_for(lambda: 1 in pads.heard(), "the click after it")
    assert not (pads.tmp_path / "started").exists()
    owner.destroy()
    pads.dpy.sync()
    pads.tap("north")
    wait_for((pads.tmp_path / "started").exists, "the program once it is open")


def test_says_what_it_is_now(pads):
    pads.be_a_mouse()
    wait_for(pads.popups, "the notification")


def test_keyboard(pads):
    """It types into the window that has the keyboard, which keeps it."""
    window = pads.make_window()
    subprocess.run([os.environ["NEXO_PADS"], "--keyboard"], env=pads.env, check=True, timeout=TIMEOUT)
    board = wait_for(pads.keyboards, "the keyboard")[0]
    assert pads.dpy.get_input_focus().focus.id == window.id
    at = board.translate_coords(pads.root, 0, 0)
    x, y = -at.x, -at.y
    width = board.get_geometry().width
    unit = (width - 15) / 15

    def key(across, row):
        return int(x + 10 + unit * across), y + 10 + row * 53 + 24

    pads.settled_pixels(x, y, width, board.get_geometry().height)
    pads.heard()
    pads.click(*key(2, 1))  # the first letter after the tabulator
    wait_for(lambda: pads.heard() == ["q"], "q")
    pads.click(*key(1, 3))  # shift, for one letter
    pads.click(*key(2, 1))
    pads.click(*key(2, 1))
    time.sleep(0.2)
    assert [k for k in pads.heard() if len(str(k)) == 1] == ["Q", "q"]
    # With the controller, whether it is a mouse or not: from the middle to the next one, and it is pressed.
    pads.tap("right")
    pads.tap("south")
    wait_for(lambda: pads.heard() == ["h"], "h, right of g")
    pads.tap("west")
    wait_for(lambda: pads.heard(), "backspace")
    pads.tap("east")
    wait_for(lambda: not pads.keyboards(), "closed")


def test_nobody_is_away_while_playing(pads):
    """The screen isn't locked while somebody plays."""
    pads.make_window()
    time.sleep(1.5)

    def idle():
        return screensaver.query_info(pads.root).idle

    assert idle() > 1000
    pads.tap("south")
    wait_for(lambda: idle() < 1000, "somebody is there")

# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
"""Notifications as programs and the user see them."""

import os
import random
import time

from conftest import SCREEN, wait_for
from jeepney import MessageType
from Xlib import X, Xatom
from Xlib.ext import xtest

EXPIRED, DISMISSED, CLOSED = 1, 2, 3
MARGIN = 16


def middle(rect):
    return rect[0] + rect[2] // 2, rect[1] + 20


def test_white_popup_in_the_top_right_corner(desktop):
    work = desktop.window()
    desktop.notify("New message", "Are you there?")
    x, y, w, h = desktop.settled(1)[0]
    assert (x + w, y) == (SCREEN[0] - MARGIN, MARGIN)
    assert desktop.pixels(x + w // 2, y + 4, 1, 1) == {"ffffff"}
    assert len(desktop.pixels(x, y, w, h)) > 10, "there has to be text"
    assert desktop.active() == work.id, "a popup must not take the focus"


def test_corners_are_round(desktop):
    desktop.notify()
    x, y, w, h = desktop.settled(1)[0]
    background = desktop.pixels(5, 5, 1, 1)
    for corner in ((x, y), (x + w - 1, y), (x, y + h - 1), (x + w - 1, y + h - 1)):
        assert desktop.pixels(*corner, 1, 1) == background, f"square at {corner}"


def test_click_goes_to_the_programs_window(desktop):
    chat = desktop.window("chat", "org.example.Chat")
    desktop.window("work")
    i = desktop.notify(hints={"desktop-entry": ("s", "org.example.chat")})
    desktop.click(*middle(desktop.settled(1)[0]))
    wait_for(lambda: desktop.active() == chat.id, "the chat window")
    assert desktop.signal("NotificationClosed") == (i, DISMISSED)
    desktop.settled(0)


def test_click_tells_a_program_that_wants_to_know(desktop):
    i = desktop.notify(actions=[("default", "Open")])
    desktop.click(*middle(desktop.settled(1)[0]))
    number, token = desktop.signal("ActivationToken")
    assert number == i and int(token.rpartition("_TIME")[2]) > 0
    assert desktop.signal("ActionInvoked") == (i, "default")


def test_click_slides_open_when_there_is_a_choice(desktop):
    i = desktop.notify("Call from Ola", "Mobile", [("take", "Answer"), ("no", "Decline")])
    closed = desktop.settled(1)[0]
    desktop.click(*middle(closed))
    wait_for(lambda: desktop.popups()[0][3] > closed[3] + 20, "the popup sliding open")
    x, y, w, h = desktop.settled(1)[0]
    assert (x, y, w) == closed[:3], "only the height may change"
    assert not [s for s in desktop.signals if s[0] == "ActionInvoked"]
    desktop.click(x + w * 3 // 4, y + h - 30)
    assert desktop.signal("ActionInvoked") == (i, "no")
    assert desktop.signal("NotificationClosed") == (i, DISMISSED)


def test_close_key_and_right_click(desktop):
    a, b = desktop.notify("a"), desktop.notify("b")
    first, second = desktop.settled(2)
    desktop.click(first[0] + first[2] - 21, first[1] + 21)
    assert desktop.signal("NotificationClosed") == (a, DISMISSED)
    assert desktop.settled(1)[0][1] == MARGIN, "the other one moves up"
    desktop.click(*middle(desktop.settled(1)[0]), number=3)
    assert desktop.signal("NotificationClosed") == (b, DISMISSED)
    assert second[1] == first[1] + first[3] + 10


def test_time_runs_out_but_not_under_the_pointer(desktop):
    i = desktop.notify(timeout=1000)
    x, y = middle(desktop.settled(1)[0])
    xtest.fake_input(desktop.dpy, X.MotionNotify, x=x, y=y)
    desktop.dpy.sync()
    time.sleep(1.5)
    assert len(desktop.popups()) == 1, "it vanished while being read"
    xtest.fake_input(desktop.dpy, X.MotionNotify, x=10, y=700)
    desktop.dpy.sync()
    assert desktop.signal("NotificationClosed") == (i, EXPIRED)


def test_replace_and_close_by_the_program(desktop):
    i = desktop.notify("Volume", "10 %")
    desktop.settled(1)
    assert desktop.notify("Volume", "20 %\n" * 5, replaces=i) == i
    desktop.settled(1)
    desktop.call("CloseNotification", "u", (i,))
    assert desktop.signal("NotificationClosed") == (i, CLOSED)
    desktop.settled(0)
    assert desktop.call("CloseNotification", "u", (12345,)).header.message_type \
        == MessageType.method_return


def test_only_some_show_and_a_flood_is_limited(desktop):
    ids = [desktop.notify(str(n)) for n in range(120)]
    assert len(set(ids)) == 120
    popups = desktop.settled(4)
    assert all(a[1] + a[3] < b[1] for a, b in zip(popups, popups[1:])), "they overlap"
    desktop.call("CloseNotification", "u", (ids[0],))
    desktop.settled(4)  # the next one takes the place


def test_panel_keeps_its_place(desktop):
    atom = desktop.dpy.intern_atom
    panel = desktop.root.create_window(0, 0, SCREEN[0], 40, 0, 0)
    panel.change_property(atom("_NET_WM_WINDOW_TYPE"), Xatom.ATOM, 32,
                          [atom("_NET_WM_WINDOW_TYPE_DOCK")])
    panel.change_property(atom("_NET_WM_STRUT_PARTIAL"), Xatom.CARDINAL, 32,
                          [0, 0, 40, 0, 0, 0, 0, 0, 0, SCREEN[0] - 1, 0, 0])
    panel.map()
    wait_for(lambda: desktop.prop(desktop.root, "_NET_WORKAREA")[1] == 40, "the panel")
    desktop.notify()
    assert desktop.settled(1)[0][1] == 40 + MARGIN


def test_picture_and_hostile_pictures(desktop):
    red = bytes([255, 0, 0] * 16)
    good = (4, 4, 12, False, 8, 3, red)
    desktop.notify(hints={"image-data": ("(iiibiiay)", good)})
    x, y, w, h = desktop.settled(1)[0]
    assert "ff0000" in desktop.pixels(x, y, w, h)
    rng = random.Random(4)
    extremes = [-2**31, -1, 0, 1, 3, 4, 5, 12, 2048, 2049, 65536, 2**31 - 1]
    for _ in range(200):
        bad = (*(rng.choice(extremes) for _ in range(3)), True,
               *(rng.choice([*extremes, 8, 8, 8]) for _ in range(2)), red[:rng.randrange(49)])
        desktop.notify(hints={"image-data": ("(iiibiiay)", bad)}, replaces=1)
    desktop.settled(1)


def test_hostile_text_and_types(desktop):
    for text in ("@sym &more", "\u202e\u0641\u0644 \U0001F600", "x" * 100_000, "ą" * 5000,
                 "a b " * 5000, "\n" * 5000, "<b>" * 3000, "%s%n%d"):
        i = desktop.notify(text, text, [(text[:50], text)] * 20,
                           {"desktop-entry": ("s", text[:200]), "urgency": ("s", "high"),
                            "image-path": ("s", "/dev/null")}, app=text, icon=text[:300])
        x, y, _, _ = desktop.settled(1)[0]
        # Opens it; without a readable choice left it closes instead.
        desktop.click(x + 150, y + 20)
        time.sleep(0.3)
        assert len(desktop.popups()) <= 1
        desktop.call("CloseNotification", "u", (i,))
        desktop.settled(0)
    wrong = desktop.call("Notify", "s", ("too little",))
    assert wrong.header.message_type == MessageType.error
    assert desktop.call("CloseNotification").header.message_type == MessageType.error


def test_second_one_is_refused_and_replace_takes_over(desktop):
    binary = os.environ["NEXO_NOTIFY"]
    assert desktop.start([binary]).wait(5) == 1
    first = desktop.notify_process
    desktop.notify_process = desktop.start([binary, "--replace"])
    assert first.wait(5) == 0
    wait_for(desktop.has_owner, "the new one")
    desktop.notify()
    desktop.settled(1)

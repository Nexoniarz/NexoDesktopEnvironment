# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
"""The pointer and the keyboard, through XTEST."""

import os
import subprocess

import pytest
from conftest import SCREEN
from Xlib import X, Xatom

TITLE_Y = 17  # the middle of the title bar at scale 1


def title(wm, w, dx=80):
    x, y, _, _ = wm.frame_rect(w)
    return x + dx, y + TITLE_Y


def test_keys_for_other_programs(wm, tmp_path):
    """The settings program shows what this prints."""
    config = tmp_path / "keys.conf"
    config.write_text("[keys]\nSuper+L = none\nSuper+E = exec:nexo-files --new\n", encoding="utf-8")
    text = subprocess.run([os.environ["NEXOWM"], "--config", config, "--print-keys"], check=True, capture_output=True,
                          text=True, timeout=10).stdout.splitlines()
    assert "Alt+F4 = close" in text and "Super+E = exec:nexo-files --new" in text
    assert not any(line.startswith("Super+L ") for line in text)


def test_click_focuses_raises_and_reaches_the_window(wm):
    a = wm.window("a", at=(100, 100))
    b = wm.window("b", at=(200, 150))
    a.change_attributes(event_mask=X.ButtonPressMask)
    wm.eventually(lambda: wm.active() == b.id, "b active")
    wm.click(120, 200)
    wm.eventually(lambda: wm.active() == a.id and wm.stacking()[-1] == a.id, "a on top")
    wm.eventually(lambda: any(wm.dpy.next_event().type == X.ButtonPress
                              for _ in range(wm.dpy.pending_events())), "the click in a")


def test_drag_title_bar(wm):
    w = wm.window(at=(300, 300))
    x, y = title(wm, w)
    wm.drag((x, y), (x + 50, y + 20), (x + 100, y + 60))
    wm.eventually(lambda: wm.frame_rect(w)[:2] == (400, 360), "the window moved")


def test_drag_sticks_to_the_edge(wm):
    w = wm.window(at=(300, 300))
    x, y = title(wm, w)
    wm.drag((x, y), (x - 200, y), (x - 292, y))
    wm.eventually(lambda: wm.frame_rect(w)[:2] == (0, 300), "the window at the edge")


def test_drop_on_the_side_tiles_and_pulling_off_restores(wm):
    w = wm.window(at=(300, 300))
    size = wm.rect(w)[2:]
    wm.drag(title(wm, w), (100, 400), (0, 400))
    wm.eventually(lambda: wm.frame_rect(w) == (0, 0, SCREEN[0] // 2, SCREEN[1]), "the left half")
    wm.drag(title(wm, w, 200), (300, 100), (500, 300))
    wm.eventually(lambda: wm.rect(w)[2:] == size, "its own size")
    x, y, width, _ = wm.frame_rect(w)
    assert x <= 500 < x + width and y <= 300 < y + 2 * TITLE_Y, "the pointer left the title bar"


def test_double_click_maximizes(wm):
    w = wm.window(at=(300, 300))
    point = title(wm, w)
    wm.click(*point)
    wm.click(*point)
    wm.eventually(lambda: wm.frame_rect(w) == (0, 0, *SCREEN), "maximized")


def test_resize_by_the_area_outside_the_corner(wm):
    w = wm.window(at=(300, 300))
    x, y, width, height = wm.frame_rect(w)
    corner = (x + width + 2, y + height + 2)
    wm.drag(corner, (corner[0] + 30, corner[1] + 40), (corner[0] + 60, corner[1] + 50))
    wm.eventually(lambda: wm.rect(w)[2:] == (360, 250), "the new size")
    assert wm.frame_rect(w)[:2] == (300, 300), "the opposite corner has to stay"


def test_super_drag_moves_from_anywhere(wm):
    w = wm.window(at=(300, 300))
    wm.key("Super_L", True)
    wm.drag((400, 450), (420, 460), (450, 500))
    wm.key("Super_L", False)
    wm.eventually(lambda: wm.frame_rect(w)[:2] == (350, 350), "the window moved")


@pytest.mark.parametrize("from_right,check", [
    (0, lambda wm, w: wm.prop(wm.root, "_NET_CLIENT_LIST") == [w.id]),
    (1, lambda wm, w: wm.frame_rect(w) == (0, 0, *SCREEN)),
    (2, lambda wm, w: not wm.visible(w)),
], ids=["close", "maximize", "minimize"])
def test_title_bar_buttons(wm, from_right, check):
    w = wm.window(at=(300, 300))
    x, y, width, _ = wm.frame_rect(w)
    wm.click(x + width - 17 - from_right * 30, y + TITLE_Y)
    if from_right == 0:
        def asked():
            return any(wm.dpy.next_event().type == X.ClientMessage
                       for _ in range(wm.dpy.pending_events()))
        wm.eventually(asked, "the request to close")
    wm.eventually(lambda: check(wm, w), "the button's effect")


def test_alt_tab(wm):
    a, b, c = (wm.window(n) for n in "abc")
    wm.eventually(lambda: wm.active() == c.id, "c active")
    wm.keys("Alt_L+Tab")
    wm.eventually(lambda: wm.active() == b.id, "the previous window")
    wm.key("Alt_L", True)
    wm.keys("Tab")
    wm.settled()  # nobody releases Alt within a millisecond
    wm.keys("Tab")
    wm.settled()
    assert wm.active() == b.id, "nothing may change before Alt is released"
    wm.key("Alt_L", False)
    wm.eventually(lambda: wm.active() == a.id, "two steps back")
    assert wm.stacking()[-1] == a.id


def test_alt_tab_escape_and_a_window_closing_meanwhile(wm):
    a, b, c = (wm.window(n) for n in "abc")
    wm.key("Alt_L", True)
    wm.keys("Tab")
    wm.settled()
    b.destroy()
    wm.eventually(lambda: b.id not in wm.stacking(), "b gone")
    wm.keys("Escape")
    wm.key("Alt_L", False)
    wm.eventually(lambda: wm.active() == c.id, "c still active")
    wm.keys("Alt_L+Tab")
    wm.eventually(lambda: wm.active() == a.id, "a")


def test_keys_work_with_caps_lock_and_without_windows(wm):
    wm.keys("Caps_Lock")
    try:
        wm.keys("Super_L+2")
        wm.eventually(lambda: wm.prop(wm.root, "_NET_CURRENT_DESKTOP") == [1], "workspace 2")
    finally:
        wm.keys("Caps_Lock")


def test_tiling_keys(wm):
    w = wm.window()
    before = wm.rect(w)
    half = SCREEN[0] // 2
    wm.keys("Super_L+Right")
    wm.eventually(lambda: wm.frame_rect(w) == (half, 0, half, SCREEN[1]), "the right half")
    wm.keys("Super_L+Shift_L+Down")
    wm.eventually(lambda: wm.frame_rect(w) == (half, SCREEN[1] // 2, half, SCREEN[1] // 2),
                  "the bottom right quarter")
    wm.keys("Super_L+Shift_L+Up")
    wm.keys("Super_L+Right")
    wm.eventually(lambda: wm.rect(w) == before, "its own place")


@pytest.mark.config("[general]\ndefault-keys = no\n[keys]\nSuper+J = minimize\n")
def test_without_the_usual_keys(wm):
    """The login screen's: a key that starts a program must not do so there."""
    w = wm.window()
    wm.keys("Alt_L+F4")
    wm.settled()
    assert wm.visible(w)
    wm.keys("Super_L+j")
    wm.eventually(lambda: not wm.visible(w), "the key that is set")


@pytest.mark.config("[keys]\nSuper+Return = exec:sh -c 'echo \"$1\" > \"$HOME/ran\"' x 'a b'\n")
def test_exec_runs_without_leaving_zombies(wm):
    wm.keys("Super_L+Return")
    ran = wm.config.parent / "ran"
    wm.eventually(lambda: ran.exists() and ran.read_text() == "a b\n", "the program")
    children = f"/proc/{wm.wm.pid}/task/{wm.wm.pid}/children"
    wm.eventually(lambda: open(children, encoding="ascii").read() == "", "the child reaped")


@pytest.fixture(params=["nexo-terminal", "xterm"])
def terminal(request, tmp_path, monkeypatch):
    """The only terminal there is; it leaves a file."""
    folder = tmp_path / "only"
    folder.mkdir()
    program = folder / request.param
    program.write_text(f"#!/bin/sh\necho {request.param} > '{tmp_path}/started'\n", encoding="ascii")
    program.chmod(0o755)
    usual = [p for p in os.environ["PATH"].split(":")
             if not any(os.path.exists(f"{p}/{name}") for name in ("nexo-terminal", "xterm"))]
    monkeypatch.setenv("PATH", ":".join([str(folder), *usual]))
    return request.param


def test_terminal_key(terminal, wm, tmp_path):
    wm.keys("Super_L+Return")
    started = tmp_path / "started"
    wm.eventually(lambda: started.exists() and started.read_text() == terminal + "\n", "the terminal")


@pytest.mark.config("[general]\nfocus = sloppy\n")
def test_focus_follows_the_pointer(wm):
    a = wm.window("a", at=(50, 100))
    b = wm.window("b", at=(600, 100))
    wm.move_pointer(150, 200)
    wm.eventually(lambda: wm.active() == a.id, "a under the pointer")
    wm.move_pointer(700, 200)
    wm.eventually(lambda: wm.active() == b.id, "b under the pointer")


def test_click_on_a_notification_keeps_the_focus(wm):
    w = wm.window("work", at=(100, 300))
    popup = wm.window("popup", (200, 80), at=(500, 20), setup=lambda p: p.change_property(
        wm.atom("_NET_WM_WINDOW_TYPE"), Xatom.ATOM, 32,
        [wm.atom("_NET_WM_WINDOW_TYPE_NOTIFICATION")]))
    popup.change_attributes(event_mask=X.ButtonPressMask)
    wm.click(550, 50)
    wm.eventually(lambda: any(wm.dpy.next_event().type == X.ButtonPress
                              for _ in range(wm.dpy.pending_events())), "the click in the popup")
    wm.settled()
    assert wm.active() == w.id


def test_corners_are_round(wm):
    w = wm.window(at=(100, 100))
    x, y, width, height = wm.frame_rect(w)
    for corner in ((x, y), (x + width - 1, y), (x, y + height - 1), (x + width - 1, y + height - 1)):
        wm.move_pointer(*corner)
        assert wm.root.query_pointer().child != wm.frame(w), f"square at {corner}"


def test_super_alone_opens_start(wm):
    """Held with another key or a click it is a modifier, and nothing else."""
    w = wm.window(at=(200, 200))
    owner = wm.root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
    owner.set_selection_owner(wm.atom("_NEXO_START"), X.CurrentTime)
    wm.dpy.sync()

    def asked():
        count = 0
        wm.dpy.sync()
        while wm.dpy.pending_events():
            event = wm.dpy.next_event()
            count += event.type == X.ClientMessage and event.client_type == wm.atom("_NEXO_START")
        return count
    wm.keys("Super_L+x")
    wm.key("Super_L", True)
    wm.click(300, 300)
    wm.key("Super_L", False)
    wm.settled()  # the click was also the start of a move
    wm.keys("Super_L+F")
    wm.eventually(lambda: "_NET_WM_STATE_FULLSCREEN" in wm.states(w), "fullscreen")
    assert asked() == 0
    wm.keys("Super_L")
    wm.eventually(lambda: asked() == 1, "the start screen")


def test_key_for_the_quick_settings(wm):
    owner = wm.root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
    owner.set_selection_owner(wm.atom("_NEXO_START"), X.CurrentTime)
    wm.key("Super_L", True)
    wm.key("a", True)

    def asked():
        wm.dpy.sync()
        events = [wm.dpy.next_event() for _ in range(wm.dpy.pending_events())]
        return [e.data[1] for e in events
                if e.type == X.ClientMessage and e.client_type == wm.atom("_NEXO_START")]
    what, when = wm.eventually(asked, "the message")[0][:2]
    assert what == 1, "the panel, not the start screen"
    owner.map()
    grabbed = wm.root.grab_keyboard(False, X.GrabModeAsync, X.GrabModeAsync, when)
    wm.key("a", False)
    wm.key("Super_L", False)
    assert grabbed == X.GrabSuccess, "the panel gets the keyboard while the keys are held"

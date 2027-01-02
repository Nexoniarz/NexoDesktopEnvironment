# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The pointer and the keyboard, through XTEST."""

import os
import subprocess
import time

import pytest
from conftest import SCREEN
from Xlib import X, Xatom, Xutil
from Xlib.ext import shape
from Xlib.error import BadDrawable, BadWindow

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


@pytest.mark.config("[general]\nmoving = outline\n")
def test_only_an_outline_follows(wm):
    """The window stays where it is until the button is released, for moving and for resizing."""
    w = wm.window()
    before = wm.rect(w)
    x, y = title(wm, w)
    wm.drag((x, y), (x + 50, y + 20), (x + 100, y + 60), release=False)
    time.sleep(0.2)
    assert wm.rect(w) == before, "it waits"
    wm.button(False)
    wm.eventually(lambda: wm.rect(w) == (before[0] + 100, before[1] + 60, *before[2:]), "it goes there at the end")


def test_drag_sticks_to_the_edge(wm):
    w = wm.window(at=(300, 300))
    x, y = title(wm, w)
    wm.drag((x, y), (x - 200, y), (x - 292, y))
    wm.eventually(lambda: wm.frame_rect(w)[:2] == (0, 300), "the window at the edge")


def shake(wm, w, times=6, pause=0.03, by=90):
    """Takes the title bar and moves it there and back."""
    x, y = title(wm, w)
    wm.move_pointer(x, y)
    wm.button(True)
    for i in range(times):
        for at in (x + by // 2, x + by, x + by // 2, x):
            wm.move_pointer(at, y)
            time.sleep(pause / 4)
    wm.button(False)
    wm.settled()


def hidden(wm, w):
    return "_NET_WM_STATE_HIDDEN" in wm.states(w)


def test_shaking_minimizes_the_others_and_brings_them_back(wm):
    others = [wm.window(at=(50, 400)), wm.window(at=(500, 400))]
    w = wm.window(at=(300, 300))
    dialog = wm.window(at=(800, 100))  # beside the title bar
    dialog.set_wm_transient_for(w)
    wm.settled()
    shake(wm, w)
    wm.eventually(lambda: all(hidden(wm, o) for o in others), "the others went away")
    assert not hidden(wm, w) and not hidden(wm, dialog), "the window and its dialog stay"
    time.sleep(0.7)  # so long a hand has to rest
    shake(wm, w)
    wm.eventually(lambda: not any(hidden(wm, o) for o in others), "they came back")
    wm.eventually(lambda: wm.active() == w.id, "the shaken one keeps the keyboard")


def test_moving_there_and_back_is_no_shaking(wm):
    other, w = wm.window(at=(50, 400)), wm.window(at=(300, 300))
    shake(wm, w, times=1)
    shake(wm, w, times=6, by=12)
    assert not hidden(wm, other)


@pytest.mark.config("[general]\nshake = off\n")
def test_without_shaking(wm):
    other, w = wm.window(at=(50, 400)), wm.window(at=(300, 300))
    shake(wm, w)
    assert not hidden(wm, other)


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


def test_resize_cursor_stays_outside_the_program(wm):
    def cursor():
        wm.settled()
        image = wm.dpy.xfixes_get_cursor_image(wm.root)
        return (image.width, image.height, image.xhot, image.yhot, bytes(str(image.cursor_image), "ascii"))
    def listen(window):  # as programs do; the frame doesn't get the motion then
        window.change_attributes(event_mask=X.StructureNotifyMask | X.PointerMotionMask)
    wm.dpy.xfixes_query_version()
    w = wm.window(at=(300, 300), setup=listen)
    x, y, width, height = wm.frame_rect(w)
    middle = (x + width // 2, y + height // 2)
    wm.move_pointer(*middle)
    usual = cursor()
    for edge in ((x + width + 2, middle[1]), (x + width - 1, middle[1])):  # beside the frame, and on its line
        wm.move_pointer(*edge)
        assert cursor() != usual, "the edge has to show that it resizes"
        wm.move_pointer(*middle)
        assert cursor() == usual, "the program has the cursor of the edge"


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


@pytest.mark.config("[keys]\nSuper+V = exec:sh -c 'echo x >> \"$HOME/ran\"'\n")
def test_a_held_key_starts_a_program_once(wm):
    ran = wm.config.parent / "ran"
    repeats = 1.2  # seconds; the server begins to repeat a key after 0.66
    wm.key("Super_L", True)
    for expected in ("x\n", "x\nx\n"):
        wm.key("v", True)
        time.sleep(repeats)
        wm.key("v", False)
        wm.eventually(lambda e=expected: ran.exists() and ran.read_text() == e, "once each time it is pressed")
    wm.key("Super_L", False)


@pytest.fixture
def pictures(tmp_path, monkeypatch):
    """A nexo-screenshot that only leaves a file."""
    folder = tmp_path / "fake"
    folder.mkdir()
    program = folder / "nexo-screenshot"
    program.write_text(f"#!/bin/sh\necho x >> '{tmp_path}/taken'\n", encoding="ascii")
    program.chmod(0o755)
    monkeypatch.setenv("PATH", f"{folder}:{os.environ['PATH']}")
    return lambda: (tmp_path / "taken").read_text().count("x") if (tmp_path / "taken").exists() else 0


@pytest.mark.parametrize("case", ["menu", "nothing", "lock", "whole screen"])
def test_pictures_while_keys_are_grabbed(pictures, wm, case):
    """With an open menu of a program, but not of a locked screen or behind a game."""
    wm.keys("Print")
    wm.eventually(lambda: pictures() == 1, "a picture, without any grab")
    size = wm.dpy.screen()
    whole = (0, 0, size.width_in_pixels, size.height_in_pixels)
    popup = wm.root.create_window(*(whole if case == "whole screen" else (50, 50, 200, 300)), 0,
                                  X.CopyFromParent, override_redirect=1)
    if case != "nothing":
        popup.map()
    if case == "lock":
        popup.set_selection_owner(wm.atom("_NEXO_LOCK_S0"), X.CurrentTime)
    assert wm.root.grab_keyboard(False, X.GrabModeAsync, X.GrabModeAsync, X.CurrentTime) == X.GrabSuccess
    wm.keys("Print")
    wm.keys("a")
    if case == "menu":
        wm.eventually(lambda: pictures() == 2, "a picture of the menu")
    time.sleep(0.3)
    assert pictures() == (2 if case == "menu" else 1)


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


def test_frames_follow_the_style(wm):
    """The corners, and buttons that have light and shade also when nobody points at them."""
    w = wm.window(at=(100, 100))
    x, y, width, _height = wm.frame_rect(w)

    def use(words):
        wm.root.change_property(wm.atom("_NEXO_THEME"), wm.atom("UTF8_STRING"), 8, words.encode())
        wm.dpy.sync()

    def cut():
        """How many pixels of the frame's first row are missing on the left."""
        rects = wm.frame(w).shape_get_rectangles(shape.SK.Bounding).rectangles
        return min((r.x for r in rects if r.y == 0), default=0)

    def button():
        """The colours of the close button at rest."""
        data = wm.root.get_image(x + width - 32, y + 4, 28, 28, X.ZPixmap, 0xFFFFFFFF).data
        return {data[i:i + 3][::-1].hex() for i in range(0, len(data), 4)}
    use("light blue round")
    wm.eventually(lambda: cut() > 5, "round")
    use("light blue square")
    wm.eventually(lambda: 0 < cut() < 5, "nearly square")
    assert "123456" not in button()
    use("light blue window-radius=0 key-radius=0 key-drawing=bevel key-lip=123456")
    wm.eventually(lambda: cut() == 0, "square")
    wm.eventually(lambda: "123456" in button(), "the shade")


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


def overlays(wm):
    """Windows of the manager's own that are over the others."""
    shown = []
    for w in wm.root.query_tree().children:
        try:
            a = w.get_attributes()
            if a.override_redirect and a.map_state == X.IsViewable and a.win_class == X.InputOutput and not \
                    w.query_tree().children and w.get_geometry().x >= 0:
                shown.append(w)
        except (BadDrawable, BadWindow):
            continue  # it went away in between
    return shown


def open_menu(wm, w):
    before = {o.id for o in overlays(wm)}
    wm.click(*title(wm, w), number=3)
    wm.eventually(lambda: {o.id for o in overlays(wm)} - before, "the menu")
    return next(o for o in overlays(wm) if o.id not in before)


def start_keys(wm, keys):
    """Moves or resizes with the arrow keys, which the manager has once its outline is there."""
    before = {o.id for o in overlays(wm)}
    wm.keys(keys)
    wm.eventually(lambda: {o.id for o in overlays(wm)} - before, "the outline")


def no_menu(wm, menu):
    wm.eventually(lambda: menu.id not in {o.id for o in overlays(wm)}, "the menu closed")


@pytest.mark.config("[general]\nxorg-warning = no\n")
def test_menu_of_the_title_bar(wm):
    w = wm.window(at=(300, 300))
    menu = open_menu(wm, w)
    wm.settled()
    assert menu.id in {o.id for o in overlays(wm)}, "the click that opens it doesn't close it"
    g = menu.get_geometry()
    wm.move_pointer(g.x + 40, g.y + 6 + 16)  # the first entry
    wm.click(g.x + 40, g.y + 6 + 16)
    wm.eventually(lambda: "_NET_WM_STATE_HIDDEN" in wm.states(w), "the window minimized")
    no_menu(wm, menu)


@pytest.mark.config("[general]\nxorg-warning = no\n")
def test_menu_by_drawing_and_letting_go(wm):
    w = wm.window(at=(300, 300))
    x, y = title(wm, w)
    wm.move_pointer(x, y)
    wm.button(True, 3)
    wm.eventually(lambda: overlays(wm), "the menu")
    wm.move_pointer(x + 40, y + 6 + 16)
    wm.button(False, 3)
    wm.eventually(lambda: "_NET_WM_STATE_HIDDEN" in wm.states(w), "the window minimized")


@pytest.mark.config("[general]\nxorg-warning = no\n")
def test_menu_by_keys(wm):
    w = wm.window(at=(300, 300))
    wm.eventually(lambda: wm.active() == w.id, "the window active")
    wm.keys("Alt_L+space")
    wm.eventually(lambda: overlays(wm), "the menu")
    wm.keys("Down")
    wm.keys("Down")
    wm.keys("Return")
    wm.eventually(lambda: "_NET_WM_STATE_MAXIMIZED_VERT" in wm.states(w), "the window maximized")
    for end in ("Escape", "Alt_L+space"):
        wm.keys("Alt_L+space")
        wm.eventually(lambda: overlays(wm), "the menu")
        wm.keys(end)
        wm.eventually(lambda: not overlays(wm), f"no menu after {end}")
    assert wm.active() == w.id


@pytest.mark.config("[general]\nxorg-warning = no\n")
def test_menu_goes_with_its_window_and_with_a_click_beside_it(wm):
    w = wm.window(at=(300, 300))
    menu = open_menu(wm, w)
    wm.click(20, 20)
    no_menu(wm, menu)
    menu = open_menu(wm, w)
    w.destroy()
    no_menu(wm, menu)
    other = wm.window("next", at=(100, 100))  # the pointer and the keys are free again
    wm.keys("Super_L+Up")
    wm.eventually(lambda: "_NET_WM_STATE_MAXIMIZED_VERT" in wm.states(other), "keys that work")


@pytest.mark.config("[general]\nxorg-warning = no\n")
def test_menu_stays_on_the_screen(wm):
    w = wm.window(at=(SCREEN[0] - 320, SCREEN[1] - 220))
    menu = open_menu(wm, w)
    g = menu.get_geometry()
    assert g.x + g.width <= SCREEN[0] and g.y + g.height <= SCREEN[1]
    wm.keys("Escape")


@pytest.mark.config("[general]\nxorg-warning = no\n")
def test_menu_for_a_title_bar_of_the_program(wm):
    w = wm.window(at=(300, 300))
    wm.message(w, "_GTK_SHOW_WINDOW_MENU", 0, 350, 340)
    wm.eventually(lambda: overlays(wm), "the menu")
    g = overlays(wm)[0].get_geometry()
    assert (g.x, g.y) == (350, 340)
    wm.keys("Escape")


@pytest.mark.config("[general]\nxorg-warning = no\n")
def test_moving_with_keys(wm):
    w = wm.window(at=(300, 300))
    x, y, width, height = wm.frame_rect(w)
    start_keys(wm, "Alt_L+F7")
    for key in ("Right", "Right", "Down", "Control_L+Left"):
        wm.keys(key)
    wm.eventually(lambda: wm.frame_rect(w) == (x + 19, y + 10, width, height), "the window moved")
    wm.keys("Return")
    wm.eventually(lambda: not overlays(wm), "the end")
    wm.keys("Left")
    wm.settled()
    assert wm.frame_rect(w)[0] == x + 19, "the arrow keys belong to the program again"


@pytest.mark.config("[general]\nxorg-warning = no\n")
def test_escape_brings_the_place_back(wm):
    w = wm.window(at=(300, 300))
    before = wm.frame_rect(w)
    wm.keys("Super_L+Up")
    wm.eventually(lambda: wm.frame_rect(w) != before, "the window maximized")
    large = wm.frame_rect(w)
    start_keys(wm, "Alt_L+F7")
    wm.keys("Right")
    wm.eventually(lambda: wm.frame_rect(w) != large, "the window moved")
    wm.keys("Escape")
    wm.eventually(lambda: wm.frame_rect(w) == large and "_NET_WM_STATE_MAXIMIZED_VERT" in wm.states(w), "it back")
    wm.keys("Super_L+Up")
    wm.eventually(lambda: wm.frame_rect(w) == before, "its own size")


@pytest.mark.config("[general]\nxorg-warning = no\n")
def test_resizing_with_keys_has_limits(wm):
    w = wm.window(size=(120, 100), at=(300, 300), setup=lambda w: w.set_wm_normal_hints(
        flags=Xutil.USPosition | Xutil.PMinSize, min_width=100, min_height=90))
    start_keys(wm, "Alt_L+F8")
    for _ in range(5):
        wm.keys("Left")
    wm.eventually(lambda: wm.rect(w)[2:] == (100, 100), "the smallest width")
    wm.keys("Right")
    wm.keys("Down")
    wm.eventually(lambda: wm.rect(w)[2:] == (110, 110), "larger at once, however often it was too small")
    wm.click(20, 20)  # ends it too
    wm.keys("Right")
    wm.settled()
    assert wm.rect(w)[2:] == (110, 110)


@pytest.mark.config("[general]\nxorg-warning = no\n")
def test_keys_do_not_lose_the_window(wm):
    w = wm.window(at=(10, 10))
    start_keys(wm, "Alt_L+F7")
    for _ in range(12):
        wm.keys("Up")
    for _ in range(50):
        wm.keys("Left")
    wm.settled()
    wm.keys("Return")
    x, y, width, _ = wm.frame_rect(w)
    assert y >= 0 and x + width > 0, "its title bar can still be reached"


@pytest.mark.config("[general]\nxorg-warning = no\n")
def test_window_goes_away_while_keys_move_it(wm):
    w = wm.window(at=(300, 300))
    start_keys(wm, "Alt_L+F7")
    wm.keys("Right")
    w.destroy()
    wm.settled()
    other = wm.window("next", at=(100, 100))
    wm.keys("Super_L+Up")
    wm.eventually(lambda: "_NET_WM_STATE_MAXIMIZED_VERT" in wm.states(other), "keys that work")


@pytest.mark.config("[general]\nxorg-warning = no\n")
def test_program_asks_for_moving_with_keys(wm):
    w = wm.window(at=(300, 300))
    x, y, width, height = wm.frame_rect(w)
    by_keys, cancel = 10, 11  # directions of the EWMH
    for end in (lambda: wm.keys("Return"), lambda: wm.message(w, "_NET_WM_MOVERESIZE", 0, 0, cancel)):
        wm.message(w, "_NET_WM_MOVERESIZE", 0, 0, by_keys)
        wm.eventually(lambda: overlays(wm), "the outline")
        wm.keys("Down")
        y += 10
        wm.eventually(lambda: wm.frame_rect(w) == (x, y, width, height), "the window moved")
        end()
        wm.eventually(lambda: not overlays(wm), "the end")

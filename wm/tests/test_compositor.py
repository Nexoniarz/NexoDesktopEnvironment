# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""Shadows, round corners and see-through windows."""

import os
import random
import signal
import time
import subprocess

import pytest
from conftest import TIMEOUT, wait_for
from Xlib import X, Xatom

GROUND, BLUE = (0xE0, 0xE0, 0xE0), (0x33, 0x66, 0x99)


@pytest.fixture
def screen(wm):
    """A window manager, a light ground, and the compositor."""
    size = wm.dpy.screen()
    ground = wm.root.create_window(0, 0, size.width_in_pixels, size.height_in_pixels, 0,
                                   X.CopyFromParent, background_pixel=0xE0E0E0, override_redirect=1)
    ground.map()
    ground.configure(stack_mode=X.Below)
    wm.log_file = open(wm.log_path.parent / "compositor.log", "wb")
    start(wm)
    yield wm
    wm.compositor.terminate()
    wm.compositor.wait(TIMEOUT)
    wm.log_file.close()
    said = (wm.log_path.parent / "compositor.log").read_text(encoding="utf-8", errors="replace")
    assert "Sanitizer" not in said and "runtime error" not in said, said


def start(wm):
    wm.compositor = subprocess.Popen([os.environ["NEXO_COMPOSITOR"]], env=wm.env,
                                     stdout=wm.log_file, stderr=wm.log_file)
    selection = wm.atom("_NET_WM_CM_S0")
    wait_for(lambda: wm.dpy.get_selection_owner(selection) != X.NONE, "the compositor")
    wait_for(lambda: pixel(wm, 1, 1) == GROUND, "the first picture")


def pixel(wm, x, y):
    data = wm.root.get_image(x, y, 1, 1, X.ZPixmap, 0xFFFFFFFF).data
    return data[2], data[1], data[0]


def shows(wm, x, y, colour):
    wm.eventually(lambda: pixel(wm, x, y) == colour, f"{colour} at {x}, {y}")


def alive(wm):
    assert wm.compositor.poll() is None, "the compositor ended"


def test_window_with_shadow_and_round_corners(screen):
    w = screen.window(at=(200, 150))
    x, y, width, height = screen.frame_rect(w)
    shows(screen, x + 150, y + 120, BLUE)
    corner = [pixel(screen, x + i, y + height - 1 - i) for i in range(8)]
    assert corner[0] != BLUE and corner[7] == BLUE, "round"
    assert any(c not in (BLUE, corner[0]) for c in corner[:6]), "and smooth"
    below = pixel(screen, x + width // 2, y + height + 4)
    far = pixel(screen, x + width // 2, y + height + 100)
    assert far == GROUND
    assert below[0] < GROUND[0] - 20 and below[0] == below[1] == below[2], "a grey shadow"


def test_moved_and_closed_windows_leave_nothing(screen):
    w = screen.window(at=(200, 150))
    shows(screen, 300, 250, BLUE)
    w.configure(x=600, y=400)
    shows(screen, 700, 500, BLUE)
    for place in ((201, 160), (300, 250), (300, 395), (190, 200)):
        shows(screen, *place, GROUND)
    w.destroy()
    for place in ((700, 500), (610, 410), (700, 645)):
        shows(screen, *place, GROUND)


def test_contents_change(screen):
    w = screen.window(at=(200, 150))
    shows(screen, 300, 250, BLUE)
    gc = w.create_gc(foreground=0xFF0000)
    w.fill_rectangle(gc, 0, 0, 300, 200)
    shows(screen, 300, 250, (0xFF, 0, 0))
    w.configure(width=500, height=400)
    w.clear_area(0, 0, 500, 400)
    shows(screen, 650, 500, BLUE)


def test_order(screen):
    a = screen.window("a", at=(100, 100))
    b = screen.window("b", at=(150, 150), setup=lambda w: w.change_attributes(background_pixel=0xFF0000))
    shows(screen, 300, 250, (0xFF, 0, 0))
    a.configure(stack_mode=X.Above)
    screen.message(a, "_NET_ACTIVE_WINDOW", 2)
    shows(screen, 300, 250, BLUE)
    b.destroy()
    shows(screen, 300, 250, BLUE)


def test_order_with_windows_that_cannot_be_seen(screen):
    """It hears late about many changes at once, some of them relative to windows without contents."""
    colours = (0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00)
    unseen = [screen.root.create_window(0, 0, 9, 9, 0, 0, window_class=X.InputOnly, override_redirect=1)
              for _ in range(3)]
    seen = [screen.root.create_window(300, 200, 200, 200, 0, X.CopyFromParent, background_pixel=colour,
                                      override_redirect=1) for colour in colours]
    for w in seen:
        w.map()
    shows(screen, 400, 300, (0xFF, 0xFF, 0))
    rng = random.Random(1)
    for _ in range(12):
        screen.compositor.send_signal(signal.SIGSTOP)
        for _ in range(8):
            w, other = rng.sample([*seen, *unseen], 2)
            w.configure(sibling=other, stack_mode=rng.choice((X.Above, X.Below)))
        screen.dpy.sync()
        order = [w.id for w in screen.root.query_tree().children]
        screen.compositor.send_signal(signal.SIGCONT)
        top = colours[max(range(len(seen)), key=lambda i: order.index(seen[i].id))]
        shows(screen, 400, 300, (top >> 16, top >> 8 & 0xFF, top & 0xFF))
        time.sleep(0.03)  # and it stays so
        shows(screen, 400, 300, (top >> 16, top >> 8 & 0xFF, top & 0xFF))


def test_see_through(screen):
    """Half of a red window on the light ground."""
    w = screen.root.create_window(300, 300, 100, 100, 0, X.CopyFromParent, background_pixel=0xFF0000,
                                  override_redirect=1)
    w.change_property(screen.atom("_NET_WM_WINDOW_OPACITY"), Xatom.CARDINAL, 32, [0x80000000])
    w.map()

    def mixed():
        red, green, blue = pixel(screen, 350, 350)
        return red > 0xE8 and 0x68 < green < 0x78 and green == blue
    screen.eventually(mixed, "both colours")
    w.delete_property(screen.atom("_NET_WM_WINDOW_OPACITY"))
    shows(screen, 350, 350, (0xFF, 0, 0))


def test_see_through_in_a_frame(screen):
    """What a program says about its window counts for the frame that the window manager puts it in."""
    w = screen.root.create_window(300, 300, 200, 200, 0, X.CopyFromParent, background_pixel=0xFF0000)
    w.change_property(screen.atom("_NET_WM_WINDOW_OPACITY"), Xatom.CARDINAL, 32, [0])
    w.map()

    def middle():
        place = w.translate_coords(screen.root, 0, 0)
        return pixel(screen, 100 - place.x, 100 - place.y)
    screen.eventually(lambda: w.get_attributes().map_state == X.IsViewable, "the window")
    time.sleep(0.1)
    assert middle() == GROUND
    w.change_property(screen.atom("_NET_WM_WINDOW_OPACITY"), Xatom.CARDINAL, 32, [0xFFFFFFFF])
    screen.eventually(lambda: middle() == (0xFF, 0, 0), "it is solid")


def test_alpha_channel(screen):
    visual = next(v for d in screen.dpy.screen().allowed_depths if d.depth == 32 for v in d.visuals)
    colours = screen.root.create_colormap(visual.visual_id, X.AllocNone)
    w = screen.root.create_window(300, 300, 100, 100, 0, 32, visual=visual.visual_id,
                                  background_pixel=0x00000000, border_pixel=0, colormap=colours,
                                  override_redirect=1)
    w.map()
    gc = w.create_gc(foreground=0xFF00FF00)
    screen.dpy.sync()
    w.fill_rectangle(gc, 0, 0, 50, 100)
    shows(screen, 320, 350, (0, 0xFF, 0))
    shows(screen, 380, 350, GROUND)


def test_fullscreen_goes_to_the_screen_directly(screen):
    w = screen.window(at=(200, 150))
    screen.message(w, "_NET_WM_STATE", 1, screen.atom("_NET_WM_STATE_FULLSCREEN"))
    shows(screen, 1, 1, BLUE)
    gc = w.create_gc(foreground=0x00FF00)
    w.fill_rectangle(gc, 0, 0, 50, 50)
    shows(screen, 10, 10, (0, 0xFF, 0))
    popup = screen.root.create_window(20, 20, 60, 60, 0, X.CopyFromParent, background_pixel=0xFF0000,
                                      override_redirect=1)
    popup.map()
    shows(screen, 40, 40, (0xFF, 0, 0))
    shows(screen, 10, 10, (0, 0xFF, 0))
    popup.destroy()
    shows(screen, 60, 60, BLUE)
    screen.message(w, "_NET_WM_STATE", 0, screen.atom("_NET_WM_STATE_FULLSCREEN"))
    shows(screen, 1, 1, GROUND)
    shows(screen, 300, 250, BLUE)


def test_maximized_windows_have_no_look(screen):
    w = screen.window(at=(200, 150))
    look = screen.atom("_NEXO_LOOK")
    frame = screen.frame(w)
    screen.eventually(lambda: list(frame.get_full_property(look, X.AnyPropertyType).value)[:2] == [12, 3],
                      "a window in use")
    assert list(frame.get_full_property(look, X.AnyPropertyType).value)[3:] == [1], "with a line around it"
    screen.message(w, "_NET_WM_STATE", 1, screen.atom("_NET_WM_STATE_MAXIMIZED_VERT"),
                   screen.atom("_NET_WM_STATE_MAXIMIZED_HORZ"))
    screen.eventually(lambda: frame.get_full_property(look, X.AnyPropertyType) is None, "square")
    shows(screen, 1, screen.dpy.screen().height_in_pixels - 2, BLUE)


def test_windows_are_fine_without_it(screen):
    """The window manager cuts the corners itself when the compositor is gone."""
    w = screen.window(at=(200, 150))
    frame = screen.frame(w)
    screen.eventually(lambda: not frame.shape_query_extents().bounding_shaped, "the compositor's corners")
    screen.compositor.kill()
    screen.compositor.wait(TIMEOUT)
    screen.eventually(lambda: frame.shape_query_extents().bounding_shaped, "its own")
    shows(screen, 300, 250, BLUE)
    start(screen)
    screen.eventually(lambda: not frame.shape_query_extents().bounding_shaped, "the compositor's again")


def corner_has_a_line(wm, window):
    """The line around the window goes on through the lower corners, over the program's window."""
    x, y, width, height = wm.frame_rect(window)
    size = 12
    line = pixel(wm, x + width // 2, y + height - 1)
    assert line not in (BLUE, GROUND)

    def like_line(px, py):
        return sum(abs(a - b) for a, b in zip(pixel(wm, px, py), line)) < 110
    for left in (x, x + width - size):
        cells = [[like_line(left + i, y + height - size + k) for i in range(size)] for k in range(size)]
        if not (all(any(row) for row in cells) and all(any(column) for column in zip(*cells))):
            return False
    return True


def test_line_around_the_lower_corners(screen):
    w = screen.window(at=(200, 150))
    shows(screen, 300, 250, BLUE)
    screen.eventually(lambda: corner_has_a_line(screen, w), "with the compositor")
    screen.compositor.kill()
    screen.compositor.wait(TIMEOUT)
    screen.eventually(lambda: corner_has_a_line(screen, w), "without it")
    w.configure(width=420, height=260)
    screen.eventually(lambda: screen.rect(w)[2:] == (420, 260) and corner_has_a_line(screen, w), "in another size")
    x, y, _width, height = screen.frame_rect(w)
    screen.move_pointer(x + 4, y + height - 4)
    wait_for(lambda: screen.frame(w).query_pointer().child == w, "the line doesn't keep the mouse from the program")
    start(screen)
    screen.eventually(lambda: corner_has_a_line(screen, w), "the compositor's again")


def test_only_one(screen):
    second = subprocess.run([os.environ["NEXO_COMPOSITOR"]], env=screen.env, capture_output=True,
                            text=True, timeout=TIMEOUT, check=False)
    assert second.returncode == 0 and "another" in second.stderr
    alive(screen)


def flood(screen, largest):
    """Windows of all kinds come and go, faster than they can be shown."""
    chance = random.Random(8)
    atoms = [screen.atom(a) for a in ("_NEXO_LOOK", "_NET_WM_WINDOW_OPACITY")]
    windows = []
    for _ in range(300):
        w = screen.root.create_window(chance.choice((-32768, -50, 0, 200, 32767)),
                                      chance.choice((-32768, -50, 0, 200, 32767)),
                                      chance.choice((1, 2, 300, largest)), chance.choice((1, 3, 200, largest)),
                                      chance.choice((0, 5, largest)), X.CopyFromParent,
                                      background_pixel=chance.randrange(1 << 24), override_redirect=1)
        w.change_property(chance.choice(atoms), chance.choice((Xatom.CARDINAL, Xatom.STRING)), 32,
                          [chance.randrange(1 << 32) for _ in range(chance.randrange(5))])
        w.map()
        windows.append(w)
        if chance.random() < 0.7:
            victim = windows.pop(chance.randrange(len(windows)))
            if chance.random() < 0.5:
                victim.configure(width=chance.randrange(1, largest), height=1, stack_mode=chance.randrange(5))
            victim.destroy()
    screen.dpy.sync()
    for w in windows:
        w.destroy()
    screen.dpy.sync()


def test_flood_leaves_nothing(screen):
    flood(screen, 400)
    for place in ((300, 250), (1, 1), (1270, 10), (10, 790)):
        shows(screen, *place, GROUND)
    alive(screen)


def test_survives_windows_of_any_size(screen):
    """X servers have no pixmaps above 32767 pixels: such windows can't be
    redirected, and now and then a stain of one stays until that place is drawn
    again. So this is only about the compositor going on."""
    flood(screen, 65535)
    w = screen.window(at=(200, 150))
    screen.eventually(lambda: list(screen.frame(w).get_full_property(
        screen.atom("_NEXO_LOOK"), X.AnyPropertyType).value)[:2] == [12, 3], "a window as usual")
    alive(screen)


def test_own_shadow_is_not_seen_through_a_window(screen):
    visual = next(v for d in screen.dpy.screen().allowed_depths if d.depth == 32 for v in d.visuals)
    colours = screen.root.create_colormap(visual.visual_id, X.AllocNone)
    w = screen.root.create_window(300, 300, 200, 200, 0, 32, visual=visual.visual_id,
                                  background_pixel=0x00000000, border_pixel=0, colormap=colours,
                                  override_redirect=1)
    w.change_property(screen.atom("_NEXO_LOOK"), Xatom.CARDINAL, 32, [12, 3])
    w.map()
    screen.eventually(lambda: pixel(screen, 400, 504)[0] < GROUND[0] - 20, "a shadow below it")
    for place in ((302, 400), (400, 302), (497, 400), (400, 497), (310, 310), (400, 400)):
        assert pixel(screen, *place) == GROUND, f"nothing darker at {place}"


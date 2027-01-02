# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""Managing windows: ICCCM and EWMH as seen by programs."""

import shutil
import signal
import struct
import subprocess
import time

import pytest
from conftest import SCREEN, TIMEOUT, wait_for
from Xlib import X, Xatom, Xutil, display
from Xlib.ext import shape
from Xlib.protocol import event, rq

ADD, TOGGLE, REMOVE = 1, 2, 0


def test_window_gets_a_frame_and_the_focus(wm):
    w = wm.window("hello")
    wm.eventually(lambda: wm.active() == w.id, "the focus")
    assert wm.frame(w) != w
    left, right, top, bottom = wm.prop(w, "_NET_FRAME_EXTENTS")
    x, y, width, height = wm.rect(w)
    assert (width, height) == (300, 200)
    assert wm.frame_rect(w) == (x - left, y - top, width + left + right, height + top + bottom)
    assert wm.prop(wm.root, "_NET_CLIENT_LIST") == [w.id]
    assert wm.prop(w, "WM_STATE")[0] == Xutil.NormalState
    assert wm.dpy.get_input_focus().focus == w


def test_requested_position_is_the_frames(wm):
    w = wm.window(at=(200, 150))
    assert wm.frame_rect(w)[:2] == (200, 150)


def test_title_bar_is_on_the_screen(wm):
    """Dialogs that open at the pointer don't know how high their title bar is."""
    w = wm.window(at=(200, -12))
    assert wm.frame_rect(w)[:2] == (200, 0)


def test_windows_avoid_each_other(wm):
    a = wm.frame_rect(wm.window("a", (300, 300)))
    b = wm.frame_rect(wm.window("b", (300, 300)))
    assert a[0] + a[2] <= b[0] or b[0] + b[2] <= a[0] or a[1] + a[3] <= b[1] or b[1] + b[3] <= a[1]


def test_maximize_and_back(wm):
    w = wm.window()
    before = wm.rect(w)
    horz, vert = wm.atom("_NET_WM_STATE_MAXIMIZED_HORZ"), wm.atom("_NET_WM_STATE_MAXIMIZED_VERT")
    wm.message(w, "_NET_WM_STATE", ADD, horz, vert)
    wm.eventually(lambda: wm.frame_rect(w) == (0, 0, *SCREEN), "maximized")
    assert {"_NET_WM_STATE_MAXIMIZED_HORZ", "_NET_WM_STATE_MAXIMIZED_VERT"} <= wm.states(w)
    wm.message(w, "_NET_WM_STATE", REMOVE, horz, vert)
    wm.eventually(lambda: wm.rect(w) == before, "the old geometry")


@pytest.mark.parametrize("says", [True, False], ids=["input shape", "extents only"])
def test_clicks_go_through_a_shadow(wm, says):
    """As around Firefox: what is below the shadow that a program draws itself gets the clicks."""
    below = wm.window("below")
    wm.message(below, "_NET_WM_STATE", ADD, *(wm.atom(f"_NET_WM_STATE_MAXIMIZED_{way}") for way in ("HORZ", "VERT")))
    wm.eventually(lambda: wm.frame_rect(below) == (0, 0, *SCREEN), "below everywhere")
    w = wm.root.create_window(100, 100, 400, 300, 0, X.CopyFromParent)
    w.change_property(wm.atom("_MOTIF_WM_HINTS"), wm.atom("_MOTIF_WM_HINTS"), 32, [2, 0, 0, 0, 0])
    w.change_property(wm.atom("_GTK_FRAME_EXTENTS"), Xatom.CARDINAL, 32, [40, 40, 40, 40])
    if says:
        w.shape_rectangles(shape.SO.Set, shape.SK.Input, 0, 0, 0, [(40, 40, 320, 220)])
    w.map()
    wm.eventually(lambda: wm.visible(w), "the program")
    x, y, width, height = wm.rect(w)

    def window_at(px, py):
        wm.root.warp_pointer(px, py)
        wm.dpy.sync()
        return wm.root.query_pointer().child.id
    wm.eventually(lambda: window_at(x + 5, y + 5) != window_at(x + width // 2, y + height // 2), "through the shadow")
    frame = window_at(x + width // 2, y + height // 2)
    assert window_at(x + width - 5, y + height - 5) != frame
    w.delete_property(wm.atom("_GTK_FRAME_EXTENTS"))
    w.shape_mask(shape.SO.Set, shape.SK.Input, 0, 0, X.NONE)
    wm.eventually(lambda: window_at(x + 5, y + 5) == frame, "without a shadow it is all its own")


def test_fullscreen_covers_everything_only_while_active(wm):
    other = wm.window("other")
    w = wm.window()
    wm.message(w, "_NET_WM_STATE", TOGGLE, wm.atom("_NET_WM_STATE_FULLSCREEN"))
    wm.eventually(lambda: wm.rect(w) == (0, 0, *SCREEN), "fullscreen")
    assert wm.prop(w, "_NET_FRAME_EXTENTS") == [0, 0, 0, 0]
    wm.message(other, "_NET_ACTIVE_WINDOW", 2)
    wm.eventually(lambda: wm.stacking()[-1] == other.id, "the other window on top")


def test_minimize_moves_the_focus_and_map_restores(wm):
    a, b = wm.window("a"), wm.window("b")
    wm.message(b, "WM_CHANGE_STATE", Xutil.IconicState)
    wm.eventually(lambda: not wm.visible(b) and wm.active() == a.id, "b minimized")
    assert "_NET_WM_STATE_HIDDEN" in wm.states(b)
    assert wm.prop(b, "WM_STATE")[0] == Xutil.IconicState
    b.map()
    wm.eventually(lambda: wm.visible(b) and wm.active() == b.id, "b back")


def test_withdraw_and_map_again(wm):
    w = wm.window()
    w.unmap()
    wm.eventually(lambda: wm.prop(wm.root, "_NET_CLIENT_LIST") == [], "the window given up")
    assert wm.frame(w) == w
    w.map()
    wm.eventually(lambda: wm.visible(w) and wm.frame(w) != w, "the window managed again")


def test_destroyed_window_leaves_nothing(wm):
    a, b = wm.window("a"), wm.window("b")
    b.destroy()
    wm.eventually(lambda: wm.active() == a.id, "the focus on a")
    assert wm.prop(wm.root, "_NET_CLIENT_LIST") == [a.id] == wm.stacking()


def test_workspaces(wm):
    a = wm.window("a")
    wm.message(wm.root, "_NET_CURRENT_DESKTOP", 1)
    wm.eventually(lambda: not wm.visible(a), "a hidden")
    b = wm.window("b")
    assert wm.prop(b, "_NET_WM_DESKTOP") == [1]
    wm.message(a, "_NET_WM_DESKTOP", 0xFFFFFFFF)
    wm.eventually(lambda: wm.visible(a), "a on all workspaces")
    wm.message(b, "_NET_WM_DESKTOP", 0)
    wm.eventually(lambda: not wm.visible(b), "b moved away")
    wm.message(b, "_NET_ACTIVE_WINDOW", 2)
    wm.eventually(lambda: wm.visible(b) and wm.active() == b.id, "b activated")
    assert wm.prop(wm.root, "_NET_CURRENT_DESKTOP") == [0]


def panel(wm, height=40):
    def setup(w):
        w.change_property(wm.atom("_NET_WM_WINDOW_TYPE"), Xatom.ATOM, 32,
                          [wm.atom("_NET_WM_WINDOW_TYPE_DOCK")])
        w.change_property(wm.atom("_NET_WM_STRUT_PARTIAL"), Xatom.CARDINAL, 32,
                          [0, 0, height, 0, 0, 0, 0, 0, 0, SCREEN[0] - 1, 0, 0])
    return wm.window("panel", (SCREEN[0], height), setup=setup)


def test_panel_reserves_space(wm):
    w = wm.window()
    wm.message(w, "_NET_WM_STATE", ADD, wm.atom("_NET_WM_STATE_MAXIMIZED_HORZ"),
               wm.atom("_NET_WM_STATE_MAXIMIZED_VERT"))
    p = panel(wm)
    wm.eventually(lambda: wm.frame_rect(w) == (0, 40, SCREEN[0], SCREEN[1] - 40), "room")
    assert wm.prop(wm.root, "_NET_WORKAREA")[:4] == [0, 40, SCREEN[0], SCREEN[1] - 40]
    assert wm.active() == w.id, "a panel must not take the focus"
    assert wm.frame_rect(p) == (0, 0, SCREEN[0], 40)
    p.destroy()
    wm.eventually(lambda: wm.frame_rect(w) == (0, 0, *SCREEN), "the space back")


def test_dialog_is_centred_and_stays_above(wm):
    parent = wm.window("parent", (600, 400))
    dialog = wm.window("dialog", (200, 100), setup=lambda w: w.set_wm_transient_for(parent))
    px, py, pw, ph = wm.frame_rect(parent)
    dx, dy, dw, dh = wm.frame_rect(dialog)
    assert abs((px + pw / 2) - (dx + dw / 2)) <= 1 and abs((py + ph / 2) - (dy + dh / 2)) <= 1
    wm.window("other")
    wm.message(parent, "_NET_ACTIVE_WINDOW", 2)
    wm.eventually(lambda: wm.stacking()[-2:] == [parent.id, dialog.id], "both on top")


def test_no_focus_for_windows_that_say_so(wm):
    a = wm.window("a")
    b = wm.window("b", setup=lambda w: w.change_property(
        wm.atom("_NET_WM_USER_TIME"), Xatom.CARDINAL, 32, [0]))
    wm.eventually(lambda: "_NET_WM_STATE_DEMANDS_ATTENTION" in wm.states(b), "the request")
    assert wm.active() == a.id


def test_close_asks_politely(wm):
    w = wm.window()
    wm.message(w, "_NET_CLOSE_WINDOW")

    def asked():
        while wm.dpy.pending_events():
            e = wm.dpy.next_event()
            if e.type == X.ClientMessage and e.data[1][0] == wm.atom("WM_DELETE_WINDOW"):
                return True
        return False
    wm.eventually(asked, "WM_DELETE_WINDOW")


def test_program_moves_and_resizes_itself(wm):
    w = wm.window()
    w.configure(x=50, y=60, width=400, height=250)
    wm.eventually(lambda: wm.frame_rect(w)[:2] == (50, 60) and wm.rect(w)[2:] == (400, 250),
                  "the new geometry")


def test_undecorated_window(wm):
    w = wm.window(setup=lambda w: w.change_property(
        wm.atom("_MOTIF_WM_HINTS"), wm.atom("_MOTIF_WM_HINTS"), 32, [2, 0, 0, 0, 0]))
    assert wm.prop(w, "_NET_FRAME_EXTENTS") == [0, 0, 0, 0]


def test_leaving_gives_windows_back_in_place(wm):
    a, b = wm.window("a", at=(100, 100)), wm.window("b", at=(500, 300))
    wm.message(b, "WM_CHANGE_STATE", Xutil.IconicState)
    wm.eventually(lambda: not wm.visible(b), "b minimized")
    wm.wm.send_signal(signal.SIGTERM)
    assert wm.wm.wait(10) == 0
    wm.dpy.sync()
    assert wm.frame(a) == a and wm.rect(a) == (100, 100, 300, 200)
    assert wm.visible(b), "nobody would be left to restore it"
    wm.wm = wm.start_wm()
    wm.eventually(lambda: wm.frame(a) != a and wm.frame_rect(a)[:2] == (100, 100), "a managed")


def test_replace(wm):
    w = wm.window(at=(100, 100))
    old = wm.wm
    refused = wm.start_wm()
    assert refused.wait(10) == 1
    wm.wm = wm.start_wm("--replace")
    assert old.wait(10) == 0
    wm.eventually(lambda: wm.check_window() and wm.frame(w) != w
                  and wm.frame_rect(w)[:2] == (100, 100), "the new manager")


def test_killed_manager_leaves_the_windows(wm):
    w = wm.window()
    wm.wm.kill()
    wm.wm.wait(10)
    wait_for(lambda: wm.frame(w) == w and wm.visible(w), "the server to give the window back")
    wm.wm = wm.start_wm()
    wm.eventually(lambda: wm.frame(w) != w, "the next manager")


def test_reload_when_asked(wm):
    """What the settings program sends after it has changed the file."""
    wm.config.write_text("[general]\nworkspaces = 3\n", encoding="utf-8")
    wm.message(wm.root, "_NEXO_RELOAD")
    wm.eventually(lambda: wm.prop(wm.root, "_NET_NUMBER_OF_DESKTOPS") == [3], "the new number")


@pytest.mark.config("[general]\nworkspaces = 2\n")
def test_reload(wm):
    assert wm.prop(wm.root, "_NET_NUMBER_OF_DESKTOPS") == [2]
    wm.config.write_text("[general]\nworkspaces = 5\ntheme = nope\n", encoding="utf-8")
    wm.wm.send_signal(signal.SIGHUP)
    wm.eventually(lambda: wm.prop(wm.root, "_NET_NUMBER_OF_DESKTOPS") == [5], "the new number")
    assert 'bad value "nope"' in wm.output()


@pytest.mark.config("[general]\ntheme = light\n")
def test_shaped_window_shows_what_is_behind(wm):
    """The shape is set before the window appears, as xeyes does."""
    def setup(w):
        w.shape_rectangles(shape.SO.Set, shape.SK.Bounding, 0, 0, 0,
                           [{"x": 0, "y": 0, "width": 50, "height": 50}])
    w = wm.window(at=(100, 100), setup=setup)
    x, y, _, _ = wm.rect(w)
    wm.settled()
    wm.move_pointer(x + 20, y + 20)
    assert wm.root.query_pointer().child == wm.frame(w)
    wm.move_pointer(x + 150, y + 150)
    assert wm.root.query_pointer().child != wm.frame(w), "the hole has to be a hole"


def test_two_monitors(wm):
    xrandr = shutil.which("xrandr")
    assert xrandr, "xrandr is needed for this test"
    half = SCREEN[0] // 2
    for name, x, output in (("left", 0, "screen"), ("right", half, "none")):
        subprocess.run([xrandr, "--setmonitor", name, f"{half}/200x{SCREEN[1]}/200+{x}+0", output],
                       env=wm.env, check=True, timeout=10)
    wm.wm.send_signal(signal.SIGHUP)
    w = wm.window(at=(half + 50, 100))
    maximize = (wm.atom("_NET_WM_STATE_MAXIMIZED_HORZ"), wm.atom("_NET_WM_STATE_MAXIMIZED_VERT"))
    wm.message(w, "_NET_WM_STATE", ADD, *maximize)
    wm.eventually(lambda: wm.frame_rect(w) == (half, 0, half, SCREEN[1]), "the right monitor")
    other = wm.window("other", at=(50, 100))
    wm.keys("Super_L+Right")
    wm.eventually(lambda: wm.frame_rect(other) == (half // 2, 0, half // 2, SCREEN[1]),
                  "half of the left monitor")


def test_the_icon_is_in_the_title_bar(wm):
    """The picture of the program, in the size that suits the bar, or else a light."""
    red, green = 0xFFFF0000, 0xFF00FF00
    w = wm.window("with a picture")
    x, y, width, _ = wm.frame_rect(w)

    def count(colour):
        wm.settled()
        data = wm.root.get_image(x, y, width, 33, X.ZPixmap, 0xFFFFFFFF).data
        return sum(int.from_bytes(data[i:i + 3], "little") == colour & 0xFFFFFF
                   for i in range(0, len(data), 4))

    assert count(red) == count(green) == 0
    icon = wm.atom("_NET_WM_ICON")
    w.change_property(icon, Xatom.CARDINAL, 32,
                      [8, 8] + [green] * 64 + [32, 32] + [red] * 1024 + [128, 128] + [green] * 16384)
    wm.eventually(lambda: count(red) >= 15 * 15, "the picture of 32 pixels, made smaller")
    assert count(green) == 0
    w.delete_property(icon)
    wm.eventually(lambda: count(red) == 0, "the light again")


def of_another_program(wm, *protocols):
    """A window with a connection of its own, which can be ended without ours."""
    other = display.Display(wm.server.display)
    other.set_error_handler(lambda *_: None)
    w = other.screen().root.create_window(0, 0, 300, 200, 0, X.CopyFromParent)
    w.set_wm_name("other")
    w.set_wm_protocols([other.intern_atom(p) for p in ("WM_DELETE_WINDOW", *protocols)])
    w.map()
    other.sync()
    wm.eventually(lambda: w.id in (wm.prop(wm.root, "_NET_CLIENT_LIST") or []), "the window")
    return other, w


def protocol_message(connection, name, seconds=TIMEOUT):
    """The data of the first message of this kind."""
    atom = connection.intern_atom(name)

    def look():
        while connection.pending_events():
            e = connection.next_event()
            if e.type == X.ClientMessage and e.data[1][0] == atom:
                return list(e.data[1])
        return None
    return wait_for(look, name, seconds)


def test_program_that_hangs_can_be_ended(wm):
    other, w = of_another_program(wm, "_NET_WM_PING")
    mine = wm.dpy.create_resource_object("window", w.id)
    x, y, width, _ = wm.frame_rect(mine)

    def title_bar():
        return wm.root.get_image(x, y, width, 24, X.ZPixmap, 0xFFFFFFFF).data
    wm.message(mine, "_NET_CLOSE_WINDOW")
    protocol_message(other, "_NET_WM_PING")
    before = title_bar()
    wait_for(lambda: title_bar() != before, "the title bar to say so", 2 * TIMEOUT)
    assert w.id in wm.prop(wm.root, "_NET_CLIENT_LIST"), "it isn't ended by itself"
    wm.message(mine, "_NET_CLOSE_WINDOW")
    wm.eventually(lambda: w.id not in (wm.prop(wm.root, "_NET_CLIENT_LIST") or []), "its end")


def test_program_that_answers_is_left_alone(wm):
    other, w = of_another_program(wm, "_NET_WM_PING")
    mine = wm.dpy.create_resource_object("window", w.id)
    for patience in (5.5, 0):  # longer than the manager waits
        wm.message(mine, "_NET_CLOSE_WINDOW")
        data = protocol_message(other, "_NET_WM_PING")
        assert data[2] == w.id
        root = other.screen().root
        root.send_event(event.ClientMessage(window=root, client_type=other.intern_atom("WM_PROTOCOLS"),
                                            data=(32, data)),
                        event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
        other.sync()
        time.sleep(patience)
        wm.settled()
    assert w.id in wm.prop(wm.root, "_NET_CLIENT_LIST")
    other.close()


class Sync:
    """The few requests of the SYNC extension that a program needs; python-xlib has none of them."""

    def __init__(self, connection):
        self.dpy = connection
        self.opcode = connection.query_extension("SYNC").major_opcode
        self.counter = connection.display.allocate_resource_id()
        self.send(0, struct.pack("=BBH", 3, 1, 0), reply=True)
        self.send(2, struct.pack("=IiI", self.counter, 0, 0))

    def send(self, minor, data, reply=False):
        class Request(rq.ReplyRequest if reply else rq.Request):
            _request = rq.Struct(rq.Card8("opcode"), rq.Opcode(minor), rq.RequestLength(), rq.Binary("data"))
            _reply = rq.Struct(rq.ReplyCode(), rq.Pad(1), rq.Card16("sequence_number"), rq.ReplyLength(), rq.Pad(24))
        Request(display=self.dpy.display, opcode=self.opcode, data=data)
        self.dpy.flush()

    def drawn(self, low, high):
        self.send(3, struct.pack("=IiI", self.counter, high, low))


def test_resizing_waits_until_the_program_has_drawn(wm):
    other = display.Display(wm.server.display)
    sync = Sync(other)
    w = other.screen().root.create_window(100, 100, 300, 200, 0, X.CopyFromParent)
    w.set_wm_normal_hints(flags=Xutil.USPosition)
    w.set_wm_protocols([other.intern_atom("_NET_WM_SYNC_REQUEST")])
    w.change_property(other.intern_atom("_NET_WM_SYNC_REQUEST_COUNTER"), Xatom.CARDINAL, 32, [sync.counter])
    w.map()
    other.sync()
    mine = wm.dpy.create_resource_object("window", w.id)
    wm.eventually(lambda: wm.visible(mine) and wm.active() == w.id, "the window")
    x, y, width, height = wm.frame_rect(mine)
    corner = (x + width + 1, y + height + 1)
    wm.drag(corner, (corner[0] + 40, corner[1] + 40), release=False)
    first = protocol_message(other, "_NET_WM_SYNC_REQUEST")
    wm.eventually(lambda: wm.rect(mine)[2:] == (340, 240), "the first size")
    start = time.monotonic()
    wm.move_pointer(corner[0] + 90, corner[1] + 90)
    wm.settled()
    if time.monotonic() - start < 0.3:  # it gives up after 0.4 seconds
        assert wm.rect(mine)[2:] == (340, 240), "not before it has drawn"
    sync.drawn(first[2], first[3])
    wm.eventually(lambda: wm.rect(mine)[2:] == (390, 290), "the next size")
    second = protocol_message(other, "_NET_WM_SYNC_REQUEST")
    assert second[2] > first[2]
    # It never says that it has drawn this one, and still gets the next.
    wm.move_pointer(corner[0] + 120, corner[1] + 120)
    wm.eventually(lambda: wm.rect(mine)[2:] == (420, 320), "a size without an answer")
    wm.button(False)
    other.close()

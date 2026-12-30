# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
"""nexo-clipboard: what was copied stays when its program ends."""

import os
import time

import pytest
from conftest import Desktop, wait_for
from Xlib import X, Xatom, display
from Xlib.protocol import event, request

LARGE = bytes(range(256)) * 4096  # 1 MiB: more than goes into one piece


@pytest.fixture
def desk(tmp_path):
    d = Desktop(tmp_path, manager=False)
    d.program = d.start([os.environ["NEXO_CLIPBOARD"]])
    wait_for(lambda: owner(d.dpy, "CLIPBOARD_MANAGER"), "nexo-clipboard")
    yield d
    d.close()


def owner(dpy, selection="CLIPBOARD"):
    w = dpy.get_selection_owner(dpy.intern_atom(selection))
    return w.id if w else 0


class Program:
    """One that copies `things`, a dict from targets to bytes."""

    def __init__(self, desk, things):
        self.dpy = display.Display(desk.display)
        self.dpy.set_error_handler(lambda *_: None)
        self.window = self.dpy.screen().root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
        self.things = {self.dpy.intern_atom(k): v for k, v in things.items()}
        self.asked, self.saved, self.pieces = [], None, None
        self.window.set_selection_owner(self.dpy.intern_atom("CLIPBOARD"), X.CurrentTime)
        self.dpy.sync()

    def answer(self):
        """Handles what has come."""
        while self.dpy.pending_events():
            e = self.dpy.next_event()
            if e.type == X.SelectionNotify:
                self.saved = e.property != X.NONE
            if e.type == X.PropertyNotify and self.pieces and e.state == X.PropertyDelete:
                where, prop, target, left = self.pieces
                where.change_property(prop, target, 8, left[:100000])
                self.pieces = (where, prop, target, left[100000:]) if left else None
            if e.type != X.SelectionRequest:
                continue
            self.asked.append(self.dpy.get_atom_name(e.target))
            prop = e.property
            if e.target == self.dpy.intern_atom("TARGETS"):
                e.requestor.change_property(prop, Xatom.ATOM, 32, [e.target, *self.things])
            elif e.target not in self.things:
                prop = X.NONE
            elif len(self.things[e.target]) > 200000:
                e.requestor.change_attributes(event_mask=X.PropertyChangeMask)
                e.requestor.change_property(prop, self.dpy.intern_atom("INCR"), 32, [1])
                self.pieces = (e.requestor, prop, e.target, self.things[e.target])
            else:
                e.requestor.change_property(prop, e.target, 8, self.things[e.target])
            e.requestor.send_event(event.SelectionNotify(
                time=e.time, requestor=e.requestor, selection=e.selection, target=e.target, property=prop))
        self.dpy.flush()

    def serve(self, until):
        def look():
            self.answer()
            return until()
        wait_for(look, f"enough questions, not only {self.asked}")

    def end(self):
        self.dpy.close()


def paste(desk, target):
    """What a program gets that pastes; None if it is refused."""
    dpy = display.Display(desk.display)
    w = dpy.screen().root.create_window(0, 0, 1, 1, 0, X.CopyFromParent, event_mask=X.PropertyChangeMask)
    prop = dpy.intern_atom("PASTED")
    w.convert_selection(dpy.intern_atom("CLIPBOARD"), dpy.intern_atom(target), prop, X.CurrentTime)
    dpy.flush()
    out, answered, pieces = b"", None, False

    def step():
        nonlocal out, answered, pieces
        while dpy.pending_events():
            e = dpy.next_event()
            if e.type == X.SelectionNotify:
                answered = e.property != X.NONE
                if not answered:
                    return True
                got = w.get_full_property(prop, X.AnyPropertyType)
                pieces = got.property_type == dpy.intern_atom("INCR")
                w.delete_property(prop)
                dpy.flush()
                if not pieces:
                    out = got.value if isinstance(got.value, bytes) else list(got.value)
                    return True
            elif pieces and e.type == X.PropertyNotify and e.state == X.PropertyNewValue:
                got = w.get_full_property(prop, X.AnyPropertyType)
                w.delete_property(prop)
                dpy.flush()
                if got is None or not got.value:
                    return True
                out += got.value
        return False
    wait_for(step, f"an answer about {target}")
    names = [dpy.get_atom_name(a) for a in out] if target == "TARGETS" and answered else None
    dpy.close()
    return names or (out if answered else None)


def end_and_wait(desk, program):
    before = owner(desk.dpy)
    program.end()
    wait_for(lambda: owner(desk.dpy) not in (0, before), "nexo-clipboard to take over")


def test_text_stays(desk):
    p = Program(desk, {"UTF8_STRING": "zażółć".encode(), "text/html": b"<b>a</b>", "application/x-own": b"x"})
    p.serve(lambda: "text/html" in p.asked)
    assert "application/x-own" not in p.asked, "only what people copy between programs"
    end_and_wait(desk, p)
    assert paste(desk, "UTF8_STRING") == "zażółć".encode()
    assert paste(desk, "text/html") == b"<b>a</b>"
    assert paste(desk, "image/png") is None
    assert {"TARGETS", "UTF8_STRING", "text/html"} <= set(paste(desk, "TARGETS"))


def test_large_picture_comes_and_goes_in_pieces(desk):
    p = Program(desk, {"image/png": LARGE})
    p.serve(lambda: "image/png" in p.asked and p.pieces is None)
    end_and_wait(desk, p)
    assert paste(desk, "image/png") == LARGE


def test_program_can_have_everything_kept(desk):
    p = Program(desk, {"UTF8_STRING": b"a", "application/x-own": b"own"})
    p.serve(lambda: "UTF8_STRING" in p.asked)
    p.window.convert_selection(p.dpy.intern_atom("CLIPBOARD_MANAGER"), p.dpy.intern_atom("SAVE_TARGETS"),
                               p.dpy.intern_atom("SAVED"), X.CurrentTime)
    p.serve(lambda: p.saved is not None)
    assert p.saved
    end_and_wait(desk, p)
    assert paste(desk, "application/x-own") == b"own"


def test_passwords_are_not_kept(desk):
    p = Program(desk, {"UTF8_STRING": b"secret", "x-kde-passwordManagerHint": b"secret"})
    p.serve(lambda: "TARGETS" in p.asked)
    until = time.monotonic() + 0.5
    while time.monotonic() < until:
        p.answer()
        time.sleep(0.02)
    assert p.asked == ["TARGETS"], "it isn't even asked for"
    p.end()
    wait_for(lambda: owner(desk.dpy) == 0, "the clipboard to be empty")


def test_emptied_clipboard_stays_empty(desk):
    p = Program(desk, {"UTF8_STRING": b"a"})
    p.serve(lambda: "UTF8_STRING" in p.asked)
    # python-xlib's own function gives a selection to windows only
    request.SetSelectionOwner(display=p.dpy.display, window=X.NONE, selection=p.dpy.intern_atom("CLIPBOARD"),
                              time=X.CurrentTime)
    p.dpy.sync()
    time.sleep(0.3)
    assert owner(desk.dpy) == 0
    p.end()


def test_silent_program_does_not_stop_it(desk):
    silent = Program(desk, {"UTF8_STRING": b"never"})
    time.sleep(0.2)
    p = Program(desk, {"UTF8_STRING": b"next"})
    p.serve(lambda: "UTF8_STRING" in p.asked)
    end_and_wait(desk, p)
    assert paste(desk, "UTF8_STRING") == b"next"
    silent.end()
    assert desk.program.poll() is None

# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""nexo-clipboard: what was copied stays when its program ends."""

import os
import time
from urllib.parse import quote

import pytest
from conftest import Desktop, wait_for
from jeepney import DBusAddress, MessageType, message_bus, new_method_call
from jeepney.io.blocking import open_dbus_connection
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


# --- what was copied before -----------------------------------------------------------

HISTORY = DBusAddress("/org/nexodesktop/Clipboard", "org.nexodesktop.Clipboard", "org.nexodesktop.Clipboard")


@pytest.fixture
def full(tmp_path):
    """With the window manager and the settings."""
    d = Desktop(tmp_path, env={"NTK_RELIEF_THEME": "dark"})
    d.settings = d.start_settings()
    d.program = d.start([os.environ["NEXO_CLIPBOARD"]])
    wait_for(lambda: owner(d.dpy, "CLIPBOARD_MANAGER"), "nexo-clipboard")
    wait_for(lambda: has_history(d), "its name on the bus")
    copy_text(d, b"probe")  # until it has the settings
    yield d
    d.close()


def has_history(d):
    bus = open_dbus_connection(d.env["DBUS_SESSION_BUS_ADDRESS"])
    try:
        return bus.send_and_get_reply(message_bus.NameHasOwner(HISTORY.bus_name), timeout=5).body[0]
    finally:
        bus.close()


def ask(d, method, signature="", *values):
    bus = open_dbus_connection(d.env["DBUS_SESSION_BUS_ADDRESS"])
    try:
        reply = bus.send_and_get_reply(new_method_call(HISTORY, method, signature, values), timeout=5)
    finally:
        bus.close()
    assert reply.header.message_type != MessageType.error, reply.body
    return reply.body[0] if reply.body else None


def texts(d):
    return [text for _, _, _, text in ask(d, "List")]


def copy_text(d, text):
    """A program that copies it and stays until it is in the list."""
    def tried():
        p = Program(d, {"UTF8_STRING": text})
        p.serve(lambda: "UTF8_STRING" in p.asked)
        time.sleep(0.05)
        found = text.decode() in texts(d)
        p.end()
        return found
    wait_for(tried, "it is remembered")


def test_history(full):
    for text in (b"one", "dwa ż".encode(), b"three"):
        copy_text(full, text)
    assert texts(full) == ["three", "dwa ż", "one", "probe"]
    copy_text(full, b"one")
    assert texts(full) == ["one", "three", "dwa ż", "probe"], "again it is the newest, and there once"
    number = ask(full, "List")[2][0]
    assert ask(full, "Choose", "uu", number, 0)
    assert paste(full, "UTF8_STRING") == "dwa ż".encode()
    assert not ask(full, "Choose", "uu", 9999, 0)
    ask(full, "Forget", "u", number)
    assert "dwa ż" not in texts(full)
    ask(full, "Clear")
    assert texts(full) == []


def test_history_of_files_and_wrong_bytes(full):
    p = Program(full, {"UTF8_STRING": b"/a", "text/uri-list": b"file:///a%20b\r\nfile:///c\r\n"})
    p.serve(lambda: "text/uri-list" in p.asked)
    wait_for(lambda: ask(full, "List")[0][1] == "files", "the files")
    assert texts(full)[0] == "file:///a%20b\nfile:///c\n"
    p.end()
    p = Program(full, {"UTF8_STRING": b"a\xff\x1b\tb"})
    p.serve(lambda: "UTF8_STRING" in p.asked)
    wait_for(lambda: texts(full)[0] == "a\ufffd\ufffd b", "only what can be shown")
    p.end()


def copy_files(d, *files):
    addresses = "".join(f"file://{quote(str(f))}\r\n" for f in files)
    p = Program(d, {"text/uri-list": addresses.encode()})
    p.serve(lambda: "text/uri-list" in p.asked)
    wait_for(lambda: ask(d, "List")[0][1] == "files", "the files")
    p.end()


def test_locations_of_files_as_text(full, tmp_path):
    files = [tmp_path / "a ż.txt", tmp_path / "b.png"]
    copy_files(full, *files)
    number = ask(full, "List")[0][0]
    assert ask(full, "ChooseLocations", "uu", number, 0)
    assert paste(full, "UTF8_STRING").decode() == "\n".join(map(str, files))
    assert paste(full, "text/uri-list") is None, "it is text now, and no files"
    wait_for(lambda: ask(full, "List")[0][1] == "text", "the locations are remembered as what they are")
    text = ask(full, "List")[0][0]
    assert not ask(full, "ChooseLocations", "uu", text, 0), "a text has no location"
    assert ask(full, "Choose", "uu", number, 0), "the files are there as well"
    assert quote(str(files[0])) in paste(full, "text/uri-list").decode()


def test_history_window_gives_locations(full, tmp_path):
    (tmp_path / "file.txt").write_text("")
    copy_files(full, tmp_path / "file.txt")
    program, _ = open_window(full)
    full.type_key("Return", shift=True)
    assert program.wait(5) == 0
    assert paste(full, "UTF8_STRING").decode() == str(tmp_path / "file.txt")


def test_many_files_are_all_counted(full, tmp_path):
    files = [tmp_path / f"{i:03}-{'x' * 60}" for i in range(200)]
    copy_files(full, *files)
    assert len(texts(full)[0].split()) == len(files)


def test_history_can_be_switched_off(full):
    full.setting("ClipboardHistory", ("b", False))
    wait_for(lambda: texts(full) == [], "it forgets at once")
    p = Program(full, {"UTF8_STRING": b"off"})
    p.serve(lambda: "UTF8_STRING" in p.asked)
    end_and_wait(full, p)
    assert texts(full) == []
    assert paste(full, "UTF8_STRING") == b"off", "the last one is still kept for its program"


def test_history_has_no_secrets(full):
    p = Program(full, {"UTF8_STRING": b"secret", "x-kde-passwordManagerHint": b"secret"})
    p.serve(lambda: "TARGETS" in p.asked)
    time.sleep(0.2)
    p.end()
    p = Program(full, {"UTF8_STRING": b"cleared later"})
    p.serve(lambda: "UTF8_STRING" in p.asked)
    wait_for(lambda: "cleared later" in texts(full), "an ordinary text")
    request.SetSelectionOwner(display=p.dpy.display, window=X.NONE, selection=p.dpy.intern_atom("CLIPBOARD"),
                              time=X.CurrentTime)
    p.dpy.sync()
    wait_for(lambda: texts(full) == ["probe"], "what is taken from the clipboard on purpose is forgotten")
    p.end()


def test_no_history_without_settings(tmp_path):
    d = Desktop(tmp_path, manager=False)
    try:
        d.program = d.start([os.environ["NEXO_CLIPBOARD"]])
        wait_for(lambda: owner(d.dpy, "CLIPBOARD_MANAGER"), "nexo-clipboard")
        wait_for(lambda: has_history(d), "its name on the bus")
        p = Program(d, {"UTF8_STRING": b"a"})
        p.serve(lambda: "UTF8_STRING" in p.asked)
        end_and_wait(d, p)
        assert texts(d) == []
    finally:
        d.close()


def open_window(d):
    before = d.prop(d.root, "_NET_CLIENT_LIST") or []
    program = d.start([os.environ["NEXO_CLIPBOARD"], "--history"])
    window = wait_for(lambda: [w for w in d.prop(d.root, "_NET_CLIENT_LIST") or [] if w not in before], "the window")[0]
    wait_for(lambda: d.active() == window, "it has the keyboard")
    return program, d.dpy.create_resource_object("window", window)


def test_history_window(full):
    for text in (b"one\n  two\nthree\nfour", b"last"):
        copy_text(full, text)
    program, window = open_window(full)
    p = window.translate_coords(full.root, 0, 0)
    wait_for(lambda: len(full.pixels(-p.x + 20, -p.y + 60, 300, 60)) > 3, "the first of them")
    full.type_key("Down")
    full.type_key("Return")
    assert program.wait(5) == 0
    assert paste(full, "UTF8_STRING") == b"one\n  two\nthree\nfour"
    program, _ = open_window(full)
    full.type_key("Escape")
    assert program.wait(5) == 0


def test_history_window_opens_once(full):
    """Asking again closes it, and it is at the same place wherever the pointer is."""
    places = []
    for at in ((100, 100), (900, 600)):
        full.move(*at)
        program, window = open_window(full)
        p = window.translate_coords(full.root, 0, 0)
        places.append((-p.x, -p.y))
        again = full.start([os.environ["NEXO_CLIPBOARD"], "--history"])
        assert again.wait(5) == 0 and program.wait(5) == 0
    assert places[0] == places[1]


def test_history_window_switches_it_on(full):
    full.setting("ClipboardHistory", ("b", False))
    wait_for(lambda: texts(full) == [], "nothing")
    program, window = open_window(full)
    p, g = window.translate_coords(full.root, 0, 0), window.get_geometry()

    def pressed():
        full.click(-p.x + g.width // 2, -p.y + 58 + 130 + 17)
        time.sleep(0.1)
        return full.setting("ClipboardHistory")
    wait_for(pressed, "it is on again")
    assert program.poll() is None
    full.type_key("Escape")
    assert program.wait(5) == 0

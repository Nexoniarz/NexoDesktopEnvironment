# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""nexo-portal, asked as xdg-desktop-portal does it."""

import os

import pytest
from conftest import Desktop, wait_for
from jeepney import DBusAddress, HeaderFields, MatchRule, MessageType, new_method_call
from jeepney.bus_messages import message_bus
from jeepney.io.blocking import open_dbus_connection

NAME = "org.freedesktop.impl.portal.desktop.nde"
PATH = "/org/freedesktop/portal/desktop"
SETTINGS = "org.freedesktop.impl.portal.Settings"
FILES = "org.freedesktop.impl.portal.FileChooser"
LOOK = "org.freedesktop.appearance"
DARK, LIGHT = 1, 2


class Portal:
    def __init__(self, desk):
        self.desk = desk
        self.bus = open_dbus_connection(desk.env["DBUS_SESSION_BUS_ADDRESS"])
        self.bus.send_and_get_reply(message_bus.AddMatch(MatchRule(type="signal", interface=SETTINGS)))
        self.answers, self.changes = {}, []
        desk.program = desk.start([os.environ["NEXO_PORTAL"]])
        wait_for(lambda: self.bus.send_and_get_reply(message_bus.NameHasOwner(NAME)).body[0], "nexo-portal")

    def send(self, interface, method, signature=None, body=(), path=PATH):
        serial = next(self.bus.outgoing_serial)
        self.bus.send(new_method_call(DBusAddress(path, NAME, interface), method, signature, body), serial=serial)
        return serial

    def receive(self):
        try:
            message = self.bus.receive(timeout=0.02)
        except TimeoutError:
            return
        if message.header.message_type == MessageType.signal:
            self.changes.append(message.body)
        else:
            self.answers[message.header.fields[HeaderFields.reply_serial]] = message

    def answer(self, serial):
        def look():
            self.receive()
            return self.answers.get(serial)
        return wait_for(look, "an answer")

    def call(self, *arguments):
        return self.answer(self.send(*arguments))

    def files(self, method, title="Pick one", handle="/a/request", parent="", **options):
        return self.send(FILES, method, "osssa{sv}", (handle, "org.example.App", parent, title, options))


@pytest.fixture
def desk(tmp_path):
    d = Desktop(tmp_path)
    d.folder = tmp_path / "docs"
    d.folder.mkdir()
    (d.folder / "a.txt").write_text("a", encoding="utf-8")
    (d.folder / "zażółć.png").write_text("b", encoding="utf-8")
    d.start_settings()
    d.portal = Portal(d)
    d.where = ("ay", bytes(d.folder) + b"\0")
    yield d
    d.portal.bus.close()
    d.close()


def window(d):
    """The file manager's window, with the folder read."""
    wait_for(lambda: d.active() in (d.prop(d.root, "_NET_CLIENT_LIST") or []), "the window")
    found = d.dpy.create_resource_object("window", d.active())
    place, size = found.translate_coords(d.root, 0, 0), found.get_geometry()
    d.settled_pixels(-place.x, -place.y, size.width, size.height)
    return found


def test_look(desk):
    p = desk.portal
    desk.setting("Theme", ("s", "light"))
    wait_for(lambda: p.receive() or [LOOK, "color-scheme", ("u", LIGHT)] == list(p.changes[-1:] and p.changes[-1])
             or p.call(SETTINGS, "Read", "ss", (LOOK, "color-scheme")).body == (("u", LIGHT),), "a light look")
    p.changes.clear()
    desk.setting("Theme", ("s", "dark"))
    wait_for(lambda: p.receive() or (LOOK, "color-scheme", ("u", DARK)) in p.changes, "the change")
    desk.setting("Accent", ("s", "rose"))
    wait_for(lambda: p.receive() or any(c[1] == "accent-color" for c in p.changes), "the accent's change")
    everything = p.call(SETTINGS, "ReadAll", "as", ([],)).body[0]
    assert everything[LOOK]["color-scheme"] == ("u", DARK)
    kind, (red, green, blue) = everything[LOOK]["accent-color"]
    assert kind == "(ddd)" and 1 >= red > max(green, blue) >= 0, "rose is rather red"


def test_namespaces(desk):
    p = desk.portal
    assert LOOK in p.call(SETTINGS, "ReadAll", "as", (["org.freedesktop.*"],)).body[0]
    assert LOOK in p.call(SETTINGS, "ReadAll", "as", ([LOOK],)).body[0]
    assert p.call(SETTINGS, "ReadAll", "as", (["org.gnome.*"],)).body[0] == {}
    assert p.call(SETTINGS, "Read", "ss", (LOOK, "nothing")).header.message_type == MessageType.error
    assert p.call(SETTINGS, "Read", "s", (LOOK,)).header.message_type == MessageType.error


def test_open_a_file(desk):
    serial = desk.portal.files("OpenFile", current_folder=desk.where)
    window(desk)
    desk.type("a.txt")
    desk.type_key("Return")
    response, results = desk.portal.answer(serial).body
    assert response == 0
    assert results["uris"] == ("as", [f"file://{desk.folder}/a.txt"])


def test_escape_cancels(desk):
    serial = desk.portal.files("OpenFile", current_folder=desk.where)
    window(desk)
    desk.type_key("Escape")
    assert desk.portal.answer(serial).body == (1, {})


def test_save_with_a_name_and_a_filter(desk):
    pictures = ("Pictures", [(0, "*.png"), (0, "*.jpg")])
    texts = ("Texts (*.txt)", [(1, "text/plain")])
    serial = desk.portal.files("SaveFile", current_folder=desk.where, current_name=("s", "../new.png"),
                               filters=("a(sa(us))", [texts, pictures]), current_filter=("(sa(us))", pictures))
    window(desk)
    desk.type_key("Return")
    response, results = desk.portal.answer(serial).body
    assert response == 0
    assert results["uris"] == ("as", [f"file://{desk.folder}/new.png"]), "a name can't lead to another folder"
    assert results["current_filter"] == ("(sa(us))", pictures)


def test_replacing_is_asked(desk):
    serial = desk.portal.files("SaveFile", current_file=("ay", bytes(desk.folder / "a.txt") + b"\0"))
    first = window(desk).id
    desk.type_key("Return")
    wait_for(lambda: desk.active() not in (0, first), "the question")
    desk.type_key("Escape")
    wait_for(lambda: desk.active() and serial not in desk.portal.answers, "the file window again")
    wait_for(lambda: len(desk.prop(desk.root, "_NET_CLIENT_LIST") or []) == 1, "only that")
    desk.type_key("Escape")
    assert desk.portal.answer(serial).body[0] == 1


def test_save_several(desk):
    names = [b"a.txt\0", b"b.txt\0"]
    serial = desk.portal.files("SaveFiles", current_folder=desk.where, files=("aay", names))
    window(desk)
    desk.type_key("Return")  # the folder that is shown
    response, results = desk.portal.answer(serial).body
    assert response == 0
    first, second = results["uris"][1]
    assert first != f"file://{desk.folder}/a.txt" and first.startswith(f"file://{desk.folder}/a")
    assert second == f"file://{desk.folder}/b.txt"


def test_several_and_only_what_fits(desk):
    (desk.folder / "b.TXT").write_text("b", encoding="utf-8")
    texts = ("Texts", [(0, "*.txt")])
    serial = desk.portal.files("OpenFile", current_folder=desk.where, multiple=("b", True), filters=("a(sa(us))", [texts]))
    window(desk)
    desk.keys("Control_L", "a")
    desk.type_key("Return")
    response, results = desk.portal.answer(serial).body
    assert response == 0
    assert results["uris"] == ("as", [f"file://{desk.folder}/a.txt", f"file://{desk.folder}/b.TXT"])


def test_only_one_if_one_is_wanted(desk):
    serial = desk.portal.files("OpenFile", current_folder=desk.where)
    window(desk)
    desk.keys("Control_L", "a")
    desk.type_key("Return")
    desk.type_key("a")
    desk.type_key("Return")
    assert desk.portal.answer(serial).body[1]["uris"] == ("as", [f"file://{desk.folder}/a.txt"])


def test_a_folder(desk):
    (desk.folder / "inner").mkdir()
    serial = desk.portal.files("OpenFile", current_folder=desk.where, directory=("b", True))
    window(desk)
    desk.type("inner")
    desk.type_key("Return")  # goes into it
    window(desk)
    desk.type_key("Return")
    assert desk.portal.answer(serial).body[1]["uris"] == ("as", [f"file://{desk.folder}/inner"])


def test_starts_where_the_last_one_was(desk):
    serial = desk.portal.files("SaveFile", current_folder=desk.where, current_name=("s", "one.txt"))
    window(desk)
    desk.type_key("Return")
    assert desk.portal.answer(serial).body[0] == 0
    wait_for(lambda: not desk.prop(desk.root, "_NET_CLIENT_LIST"), "the window is gone")
    serial = desk.portal.files("SaveFile", current_name=("s", "two.txt"))
    window(desk)
    desk.type_key("Return")
    assert desk.portal.answer(serial).body[1]["uris"] == ("as", [f"file://{desk.folder}/two.txt"])


def test_without_the_file_manager(tmp_path):
    d = Desktop(tmp_path)
    try:
        d.env["PATH"] = str(tmp_path / "none")
        portal = Portal(d)
        assert portal.answer(portal.files("OpenFile")).body == (2, {})
        portal.bus.close()
    finally:
        d.close()


def test_program_closes_it_and_parent(desk):
    parent = desk.window("app")
    serial = desk.portal.files("OpenFile", handle="/a/b", parent=f"x11:{parent.id:x}")
    wait_for(lambda: desk.active() not in (0, parent.id), "the window")
    assert window(desk).get_wm_transient_for().id == parent.id
    desk.portal.call("org.freedesktop.impl.portal.Request", "Close", None, (), "/a/b")
    assert desk.portal.answer(serial).body == (1, {})


def test_hostile_requests(desk):
    p = desk.portal
    odd = {"filters": ("s", "no"), "current_filter": ("u", 1), "current_folder": ("s", "x"), "multiple": ("s", "yes"),
           "files": ("as", ["x"]), "current_name": ("s", "..")}
    serials = [p.files("OpenFile", title="%s%n\t@", handle=f"/h/{i}", parent="x11:zz", **odd) for i in range(20)]
    wait_for(lambda: p.receive() or len(p.answers) >= 4, "refusals of too many windows")
    assert all(m.body[0] == 2 for m in p.answers.values())
    for i in range(20):
        p.send("org.freedesktop.impl.portal.Request", "Close", None, (), f"/h/{i}")
    for serial in serials:
        assert p.answer(serial).body[0] in (1, 2)
    assert p.call(FILES, "OpenFile", "s", ("x",)).header.message_type == MessageType.error
    assert desk.program.poll() is None

# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""nexo-polkit-agent, with a polkit and a helper made of a few lines."""

import os
import pwd
import socketserver
import threading
import time

import pytest
from conftest import TIMEOUT, Desktop, wait_for
from jeepney import DBusAddress, HeaderFields, MessageType, new_error, new_method_call, new_method_return
from jeepney.bus_messages import message_bus
from jeepney.io.blocking import open_dbus_connection

NAME = "org.freedesktop.PolicyKit1"
AGENT = "org.freedesktop.PolicyKit1.AuthenticationAgent"
ME = pwd.getpwuid(os.getuid()).pw_name

# Like polkit-agent-helper-1; notes whom it was asked about, and the cookie.
HELPER = """#!/bin/sh
read -r cookie
echo "$1 $cookie" >> "$0.asked"
echo 'PAM_PROMPT_ECHO_OFF Has\\305\\202o: '
read -r password
if [ "$password" = "right" ]; then echo SUCCESS; else echo FAILURE; fi
"""


class Polkit:
    def __init__(self, desk):
        self.bus = open_dbus_connection(desk.env["DBUS_SYSTEM_BUS_ADDRESS"])
        self.bus.send_and_get_reply(message_bus.RequestName(NAME))
        self.agent = self.path = self.subject = None
        self.answers = {}

    def handle(self):
        """What has come: the agent signing up, and its answers."""
        try:
            message = self.bus.receive(timeout=0.02)
        except TimeoutError:
            return
        fields = message.header.fields
        if message.header.message_type == MessageType.method_call:
            if fields[HeaderFields.member] == "RegisterAuthenticationAgent":
                self.agent = fields[HeaderFields.sender]
                self.subject, _, self.path = message.body
            self.bus.send(new_method_return(message))
        elif HeaderFields.reply_serial in fields:
            good = message.header.message_type == MessageType.method_return
            self.answers[fields[HeaderFields.reply_serial]] = "" if good else fields[HeaderFields.error_name]

    def signed_up(self):
        def look():
            self.handle()
            return self.agent
        wait_for(look, "the agent")

    def call(self, method, signature, body, bus=None):
        bus = bus or self.bus
        serial = next(bus.outgoing_serial)
        bus.send(new_method_call(DBusAddress(self.path, self.agent, AGENT), method, signature, body), serial=serial)
        return serial

    def begin(self, cookie="cookie-1", uids=(os.getuid(),), text="Zażółć: a program wants to do something", bus=None):
        people = [("unix-user", {"uid": ("u", uid)}) for uid in uids]
        return self.call("BeginAuthentication", "sssa{ss}sa(sa{sv})",
                         ("org.example.do", text, "", {"a": "b"}, cookie, people), bus)

    def answer(self, serial):
        def look():
            self.handle()
            return serial in self.answers
        wait_for(look, "an answer")
        return self.answers[serial]


@pytest.fixture
def desk(tmp_path):
    d = Desktop(tmp_path)
    d.env["XDG_SESSION_ID"] = "7"
    d.helper = tmp_path / "helper"
    d.helper.write_text(HELPER, encoding="utf-8")
    d.helper.chmod(0o755)
    d.polkit = Polkit(d)
    d.run = lambda helper: setattr(d, "program", d.start([os.environ["NEXO_POLKIT_AGENT"], "--helper", str(helper)]))
    yield d
    d.polkit.bus.close()
    d.close()


@pytest.fixture
def asked(desk):
    desk.run(desk.helper)
    desk.polkit.signed_up()
    return desk


def window(d, before=0):
    """The open one; not that with the ID `before`, which may be about to go."""
    wait_for(lambda: d.active() != before and d.active() in (d.prop(d.root, "_NET_CLIENT_LIST") or []), "the window")
    w = d.dpy.create_resource_object("window", d.active())
    assert w.get_wm_class()[1] == "Nexo-polkit-agent"
    return w


def no_window(d):
    wait_for(lambda: not d.prop(d.root, "_NET_CLIENT_LIST"), "no window")


def notes(d):
    file = d.helper.with_name("helper.asked")
    return file.read_text(encoding="utf-8").splitlines() if file.exists() else []


def test_right_password(asked):
    assert asked.polkit.subject == ("unix-session", {"session-id": ("s", "7")})
    serial = asked.polkit.begin()
    window(asked)
    asked.type("right")
    asked.type_key("Return")
    assert asked.polkit.answer(serial) == ""
    assert notes(asked) == [f"{ME} cookie-1"]
    no_window(asked)


def test_wrong_password_can_be_given_again(asked):
    serial = asked.polkit.begin()
    window(asked)
    asked.type("wrong")
    asked.type_key("Return")
    wait_for(lambda: len(notes(asked)) == 2, "another try")
    asked.type("right")
    asked.type_key("Return")
    assert asked.polkit.answer(serial) == ""


def test_escape_refuses(asked):
    serial = asked.polkit.begin()
    window(asked)
    asked.type_key("Escape")
    assert asked.polkit.answer(serial) == NAME + ".Error.Cancelled"
    no_window(asked)


def test_polkit_cancels_and_the_next_question_comes(asked):
    first, second, third = (asked.polkit.begin(f"cookie-{i}") for i in (1, 2, 3))
    before = window(asked).id
    asked.polkit.call("CancelAuthentication", "s", ("cookie-2",))
    assert asked.polkit.answer(second) == NAME + ".Error.Cancelled"
    asked.polkit.call("CancelAuthentication", "s", ("cookie-1",))
    assert asked.polkit.answer(first) == NAME + ".Error.Cancelled"
    wait_for(lambda: notes(asked)[-1:] == [f"{ME} cookie-3"], "the third question")
    window(asked, before)
    asked.type("right")
    asked.type_key("Return")
    assert asked.polkit.answer(third) == ""


def test_only_polkit_may_ask(asked):
    other = open_dbus_connection(asked.env["DBUS_SYSTEM_BUS_ADDRESS"])
    serial = asked.polkit.begin(bus=other)
    end = time.monotonic() + TIMEOUT
    while True:
        message = other.receive(timeout=end - time.monotonic())
        if message.header.fields.get(HeaderFields.reply_serial) == serial:
            break
    other.close()
    assert message.header.message_type == MessageType.error
    assert not asked.prop(asked.root, "_NET_CLIENT_LIST")
    assert notes(asked) == []


def test_bad_questions(asked):
    nobody = 4_000_000_000
    assert asked.polkit.answer(asked.polkit.begin(uids=())).endswith("Failed")
    assert asked.polkit.answer(asked.polkit.begin(uids=(nobody,))).endswith("Failed")
    assert asked.polkit.answer(asked.polkit.begin(cookie="two\nlines")).endswith("InvalidArgs")
    assert notes(asked) == []


def test_choice_of_administrators(asked):
    """With root and us, ours is the first; the keyboard goes to the other."""
    serial = asked.polkit.begin(uids=(0, os.getuid()))
    window(asked)
    wait_for(lambda: notes(asked) == [f"{ME} cookie-1"], "our own name first")
    asked.type("right")
    asked.type_key("Return")
    assert asked.polkit.answer(serial) == ""


def test_helper_at_a_socket(desk):
    seen = []

    class Handler(socketserver.StreamRequestHandler):
        def handle(self):
            seen.extend(self.rfile.readline().decode().strip() for _ in range(2))
            self.wfile.write(b"PAM_PROMPT_ECHO_OFF Password: \n")
            seen.append(self.rfile.readline().decode().strip())
            self.wfile.write(b"SUCCESS\n")
    path = desk.sockets / "helper"
    with socketserver.UnixStreamServer(str(path), Handler) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        desk.run(path)
        desk.polkit.signed_up()
        serial = desk.polkit.begin()
        window(desk)
        desk.type("right")
        desk.type_key("Return")
        assert desk.polkit.answer(serial) == ""
        server.shutdown()
    assert seen == [ME, "cookie-1", "right"]


def test_missing_helper_is_said(desk):
    desk.run(desk.tmp_path / "nothing")
    desk.polkit.signed_up()
    serial = desk.polkit.begin()
    window(desk)
    desk.type_key("Return")
    time.sleep(0.2)
    assert serial not in desk.polkit.answers and desk.program.poll() is None
    desk.type_key("Escape")
    assert desk.polkit.answer(serial).endswith("Cancelled")


def test_ends_while_it_asks(asked):
    asked.polkit.begin()
    window(asked)  # close() sends SIGTERM, and looks how it ends


def test_another_agent_is_there(desk):
    bus = desk.polkit.bus
    desk.run(desk.helper)

    def refuse():
        try:
            message = bus.receive(timeout=0.02)
        except TimeoutError:
            return False
        if message.header.message_type != MessageType.method_call:
            return False
        bus.send(new_error(message, NAME + ".Error.Failed", "s", ("there is one",)))
        return True
    wait_for(refuse, "the agent")
    assert desk.program.wait(TIMEOUT) == 0

# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""Headphones that tell about their battery only in the maker's own way."""

import socket

from conftest import TIMEOUT, wait_for
from jeepney import DBusAddress, HeaderFields, MessageType, new_method_call, new_method_return
from jeepney.io.blocking import open_dbus_connection
from system_services import ADAPTER, DEVICE, Service
from test_quick import desk, service  # noqa: F401 (a fixture)

UUID = "edf00000-edfe-dfed-fedf-edfedfedfedf"
QUESTION, HEAD = bytes.fromhex("aaecd0000066"), bytes.fromhex("bbecd00001")
PLAIN, EDIFIER = ADAPTER + "/dev_1", ADAPTER + "/dev_2"


def telling(percent):
    answer = HEAD + bytes([percent ^ 0xA5])
    return answer + bytes([sum(answer) & 0xFF])


class BlueZ(Service):
    """Gives a connection to whoever has the profile, and asks who tells of batteries."""

    def __init__(self, address):
        def device(services):
            return {DEVICE: {"Connected": ("b", True), "UUIDs": ("as", services)}}
        self.address, self.ends, self.listed = address, [], []
        super().__init__(address, "org.bluez", {PLAIN: device(["0000110b"]), EDIFIER: device([UUID])})

    def answer(self, message, name, path):
        sender = message.header.fields[HeaderFields.sender]
        if name == "RegisterProfile":
            self.profile = DBusAddress(message.body[0], sender, "org.bluez.Profile1")
        elif name == "ConnectProfile":
            ours, theirs = socket.socketpair()
            ours.settimeout(TIMEOUT)
            bus = open_dbus_connection(self.address, enable_fds=True)
            reply = bus.send_and_get_reply(new_method_call(self.profile, "NewConnection", "oha{sv}", (path, theirs, {})),
                                           timeout=TIMEOUT)
            assert reply.header.message_type == MessageType.method_return
            bus.close()
            theirs.close()
            self.ends.append(ours)
        elif name == "RegisterBatteryProvider":
            self.bus.send(new_method_call(DBusAddress(message.body[0], sender, "org.freedesktop.DBus.ObjectManager"),
                                          "GetManagedObjects"))
        return new_method_return(message)

    def replied(self, message):
        if message.header.message_type == MessageType.method_return and message.body:
            self.listed.append(message.body[0])


def test_battery_of_headphones(desk):  # noqa: F811
    bluez = service(desk, BlueZ)
    desk.start_settings()
    wait_for(lambda: bluez.ends, "a connection")
    assert bluez.called("ConnectProfile") == [(EDIFIER, (UUID,))], "only the headphones, and only that service"
    end = bluez.ends[0]
    assert end.recv(64) == QUESTION
    answer = telling(60)
    end.sendall(answer[:3])  # it may come in parts
    end.sendall(answer[3:])
    wait_for(lambda: bluez.listed, "the battery")
    (path, interfaces), = bluez.listed[0].items()
    assert path.endswith("/dev_2")
    battery = interfaces["org.bluez.BatteryProvider1"]
    assert battery["Percentage"] == ("y", 60) and battery["Device"] == ("o", EDIFIER)
    assert end.recv(64) == b"", "it hangs up, or the maker's program could not connect"
    bluez.change(EDIFIER, DEVICE, Connected=("b", False))
    bluez.change(EDIFIER, DEVICE, Connected=("b", True))
    end.close()


def test_silent_headphones(desk):  # noqa: F811
    """Settings work on, and nothing is told."""
    bluez = service(desk, BlueZ)
    desk.start_settings()
    wait_for(lambda: bluez.ends, "a connection")
    end = bluez.ends[0]
    assert end.recv(64) == QUESTION
    end.sendall(b"\xbb\xec\xd0\xff\xff" + b"x" * 5000)
    try:
        assert end.recv(64) == b"", "it hangs up"
    except ConnectionResetError:
        pass  # likewise, with some of that unread
    assert desk.setting("Accent") == "blue" and not bluez.listed

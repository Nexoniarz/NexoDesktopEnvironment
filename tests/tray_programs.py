# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""Programs with an icon in the tray, one of each kind."""

import threading

from conftest import TIMEOUT
from jeepney import (DBusAddress, HeaderFields, MessageType, message_bus, new_error,
                     new_method_call, new_method_return, new_signal)
from jeepney.io.blocking import open_dbus_connection
from Xlib import X
from Xlib.protocol import event

ITEM = "org.kde.StatusNotifierItem"
WATCHER = DBusAddress("/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher",
                      "org.kde.StatusNotifierWatcher")


def pixmap(argb, side=22):
    return ("a(iiay)", [(side, side, bytes(argb) * (side * side))])


class BusItem:
    """A StatusNotifierItem with a menu, served by a thread of its own."""

    def __init__(self, address, properties=None, menu=True, activate=True):
        self.calls = []
        self.activate = activate
        self.properties = {"Id": ("s", "test"), "Title": ("s", "Test"), "Status": ("s", "Active"),
                           "IconPixmap": pixmap([255, 0, 200, 255]),
                           "Menu": ("o", "/Menu" if menu else "/NO_DBUSMENU"),
                           **(properties or {})}
        self.bus = open_dbus_connection(address)
        self.name = self.bus.unique_name
        # The bar asks back before it answers, so this doesn't wait for the answer.
        self.bus.send(new_method_call(WATCHER, "RegisterStatusNotifierItem", "s", (self.name,)))
        self.running = True
        self.thread = threading.Thread(target=self.serve, daemon=True)
        self.thread.start()

    def serve(self):
        while self.running:
            try:
                message = self.bus.receive(timeout=0.1)
            except TimeoutError:
                continue
            except (OSError, ConnectionError):
                return
            if message.header.message_type != MessageType.method_call:
                continue
            name = message.header.fields[HeaderFields.member]
            self.calls.append((name, message.body))
            self.bus.send(self.answer(message, name))

    def answer(self, message, name):
        if name == "GetAll":
            return new_method_return(message, "a{sv}", (self.properties,))
        if name == "AboutToShow":
            return new_method_return(message, "b", (False,))
        if name == "GetLayout":
            entry = "(ia{sv}av)"
            children = [
                (entry, (5, {"label": ("s", "_First")}, [])),
                (entry, (6, {"type": ("s", "separator")}, [])),
                (entry, (7, {"label": ("s", "Hidden"), "visible": ("b", False)}, [])),
                (entry, (8, {"label": ("s", "Off"), "enabled": ("b", False)}, [])),
                (entry, (9, {"label": ("s", "Second"), "toggle-type": ("s", "checkmark"),
                             "toggle-state": ("i", 1)}, []))]
            return new_method_return(message, "u(ia{sv}av)", (1, (0, {}, children)))
        if name == "Activate" and not self.activate:
            return new_error(message, "org.freedesktop.DBus.Error.UnknownMethod")
        return new_method_return(message)

    def change(self, signal, **properties):
        self.properties.update(properties)
        self.bus.send(new_signal(DBusAddress("/StatusNotifierItem", interface=ITEM), signal))

    def called(self, name):
        return [body for call, body in self.calls if call == name]

    def close(self):
        self.running = False
        self.thread.join(TIMEOUT)
        self.bus.close()


class FakeLogin:
    """logind, which only writes down what it is asked for."""

    def __init__(self, address):
        self.calls = []
        self.bus = open_dbus_connection(address)
        self.bus.send_and_get_reply(message_bus.RequestName("org.freedesktop.login1"))

    def asked(self):
        try:
            while True:
                message = self.bus.receive(timeout=0.01)
                if message.header.message_type == MessageType.method_call:
                    self.calls.append(message.header.fields[HeaderFields.member])
                    self.bus.send(new_method_return(message))
        except TimeoutError:
            return self.calls


def embed(d, colour):
    """An icon that is a window; returns it."""
    selection = d.dpy.intern_atom("_NET_SYSTEM_TRAY_S0")
    owner = d.dpy.get_selection_owner(selection)
    assert owner != X.NONE, "nobody takes tray icons"
    w = d.root.create_window(0, 0, 100, 100, 0, X.CopyFromParent, background_pixel=colour,
                             event_mask=X.StructureNotifyMask | X.ButtonPressMask)
    owner.send_event(event.ClientMessage(
        window=owner, client_type=d.dpy.intern_atom("_NET_SYSTEM_TRAY_OPCODE"),
        data=(32, [X.CurrentTime, 0, w.id, 0, 0])))
    d.dpy.sync()
    return w

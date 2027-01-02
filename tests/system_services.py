# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""Pretended NetworkManager, BlueZ and UDisks, on the test's own bus."""

import threading

from conftest import TIMEOUT
from jeepney import (DBusAddress, HeaderFields, MessageType, message_bus, new_error,
                     new_method_call, new_method_return, new_signal)
from jeepney.io.blocking import open_dbus_connection

PROPERTIES = "org.freedesktop.DBus.Properties"


class Service:
    """Objects behind an ObjectManager; writes down what it is asked for."""

    def __init__(self, address, name, objects):
        self.objects = objects  # path: {interface: {property: (type, value)}}
        self.calls = []
        self.bus = open_dbus_connection(address)
        self.bus.send_and_get_reply(message_bus.RequestName(name), timeout=TIMEOUT)
        self.running = True
        self.thread = threading.Thread(target=self.serve, daemon=True)
        self.thread.start()

    def serve(self):
        while self.running:
            try:
                message = self.bus.receive(timeout=0.05)
            except TimeoutError:
                continue
            except (OSError, ConnectionError):
                return
            if message.header.message_type in (MessageType.method_return, MessageType.error):
                self.replied(message)
            if message.header.message_type != MessageType.method_call:
                continue
            fields = message.header.fields
            name, path = fields[HeaderFields.member], fields[HeaderFields.path]
            if name == "GetManagedObjects":
                self.bus.send(new_method_return(message, "a{oa{sa{sv}}}", (self.objects,)))
                continue
            self.calls.append((name, path, message.body))
            if name == "Set":
                interface, prop, value = message.body
                self.bus.send(new_method_return(message))
                self.change(path, interface, **{prop: value})
            else:
                answer = self.answer(message, name, path)
                if answer:  # None: it comes later
                    self.bus.send(answer)

    def replied(self, message):
        """An answer to what the service itself has asked."""

    def answer(self, message, name, path):
        return new_method_return(message)

    def change(self, path, interface, **properties):
        self.objects[path][interface].update(properties)
        self.bus.send(new_signal(DBusAddress(path, interface=PROPERTIES), "PropertiesChanged",
                                 "sa{sv}as", (interface, properties, [])))

    def add(self, path, interfaces):
        self.objects[path] = interfaces
        self.bus.send(new_signal(DBusAddress("/", interface="org.freedesktop.DBus.ObjectManager"),
                                 "InterfacesAdded", "oa{sa{sv}}", (path, interfaces)))

    def remove(self, path):
        interfaces = list(self.objects.pop(path))
        self.bus.send(new_signal(DBusAddress("/", interface="org.freedesktop.DBus.ObjectManager"),
                                 "InterfacesRemoved", "oas", (path, interfaces)))

    def called(self, name):
        return [(path, body) for call, path, body in self.calls if call == name]

    def close(self):
        self.running = False
        self.thread.join(TIMEOUT)
        self.bus.close()


NM = "org.freedesktop.NetworkManager"
NM_PATH = "/org/freedesktop/NetworkManager"
WIFI = NM_PATH + "/Devices/3"
CABLE = NM_PATH + "/Devices/2"
IP4 = NM_PATH + "/IP4Config/1"
PSK, SAE, EAP = 0x100, 0x400, 0x200


class NetworkManager(Service):
    def __init__(self, address, points=(("Home", 80, PSK), ("Cafe", 60, 0), ("Office", 40, EAP)),
                 saved=("Home",), cable=False, vpns=()):
        self.saved = {f"{NM_PATH}/Settings/{i}": name for i, name in enumerate(saved)}
        self.vpns = {f"{NM_PATH}/Settings/{100 + i}": name for i, name in enumerate(vpns)}
        objects = {
            NM_PATH: {NM: {"WirelessEnabled": ("b", True), "PrimaryConnection": ("o", "/"),
                           "ActivatingConnection": ("o", "/")}},
            WIFI: {f"{NM}.Device": {"State": ("u", 30), "DeviceType": ("u", 2)},
                   f"{NM}.Device.Wireless": {
                       "AccessPoints": ("ao", [self.point(i) for i in range(len(points))]),
                       "ActiveAccessPoint": ("o", "/")}},
            f"{NM_PATH}/ActiveConnection/1": {f"{NM}.Connection.Active": {
                "State": ("u", 2), "Type": ("s", "802-11-wireless")}}}
        if cable:
            objects[CABLE] = {
                f"{NM}.Device": {"State": ("u", 100), "DeviceType": ("u", 1), "Interface": ("s", "test0"),
                                 "HwAddress": ("s", "02:00:00:00:00:01"), "Ip4Config": ("o", IP4),
                                 "ActiveConnection": ("o", f"{NM_PATH}/ActiveConnection/2")},
                f"{NM}.Device.Wired": {"Carrier": ("b", True), "Speed": ("u", 2500)}}
            objects[f"{NM_PATH}/ActiveConnection/2"] = {f"{NM}.Connection.Active": {
                "State": ("u", 2), "Type": ("s", "802-3-ethernet"), "Uuid": ("s", "cable-uuid")}}
            objects[IP4] = {f"{NM}.IP4Config": {
                "AddressData": ("aa{sv}", [{"address": ("s", "192.0.2.7"), "prefix": ("u", 24)}]),
                "NameserverData": ("aa{sv}", [{"address": ("s", "192.0.2.1")}]),
                "Gateway": ("s", "192.0.2.1")}}
        for i, (name, strength, keys) in enumerate(points):
            ssid = name if isinstance(name, bytes) else name.encode()
            objects[self.point(i)] = {f"{NM}.AccessPoint": {
                "Ssid": ("ay", ssid), "Strength": ("y", strength), "Flags": ("u", 1 if keys else 0),
                "WpaFlags": ("u", 0), "RsnFlags": ("u", keys)}}
        for path in (*self.saved, *self.vpns):
            objects[path] = {f"{NM}.Settings.Connection": {"Unsaved": ("b", False)}}
        super().__init__(address, NM, objects)

    @staticmethod
    def point(number):
        return f"{NM_PATH}/AccessPoint/{number}"

    def answer(self, message, name, path):
        if name == "GetSettings" and path in self.vpns:
            return new_method_return(message, "a{sa{sv}}", ({"connection": {
                "id": ("s", self.vpns[path]), "uuid": ("s", self.vpns[path] + "-uuid"), "type": ("s", "wireguard")}},))
        if name == "GetSettings":
            ssid = self.saved[path].encode()
            return new_method_return(message, "a{sa{sv}}", ({
                "connection": {"id": ("s", "x")},
                "802-11-wireless": {"ssid": ("ay", ssid)}},))
        if name == "AddAndActivateConnection":
            return new_method_return(message, "oo", (NM_PATH + "/Settings/9",
                                                     NM_PATH + "/ActiveConnection/9"))
        if name == "ActivateConnection":
            return new_method_return(message, "o", (NM_PATH + "/ActiveConnection/1",))
        return new_method_return(message)

    def connected(self, number):
        self.change(WIFI, f"{NM}.Device.Wireless", ActiveAccessPoint=("o", self.point(number)))
        self.change(WIFI, f"{NM}.Device", State=("u", 100))
        self.change(NM_PATH, NM, PrimaryConnection=("o", NM_PATH + "/ActiveConnection/1"))

    def vpn_started(self, number, on=True):
        active = f"{NM_PATH}/ActiveConnection/{100 + number}"
        self.objects.setdefault(active, {f"{NM}.Connection.Active": {
            "Type": ("s", "wireguard"), "Connection": ("o", f"{NM_PATH}/Settings/{100 + number}")}})
        self.objects[active][f"{NM}.Connection.Active"]["State"] = ("u", 2 if on else 4)
        self.bus.send(new_signal(DBusAddress("/org/freedesktop", interface="org.freedesktop.DBus.ObjectManager"),
                                 "InterfacesAdded", "oa{sa{sv}}", (active, self.objects[active])))

    def failed(self):
        self.change(WIFI, f"{NM}.Device", State=("u", 120))
        self.change(WIFI, f"{NM}.Device", State=("u", 30))


ADAPTER = "/org/bluez/hci0"
DEVICE = "org.bluez.Device1"
CODE = 4711


class BlueZ(Service):
    """Its unpaired device asks whether both show the CODE."""

    def __init__(self, address):
        def device(name, paired, connected=False):
            return {DEVICE: {"Alias": ("s", name), "Name": ("s", name), "Paired": ("b", paired),
                             "Connected": ("b", connected), "Icon": ("s", "audio-headset")}}
        self.agent = self.question = None
        self.away = set()  # paths of devices that only connect while there is a search
        super().__init__(address, "org.bluez", {
            ADAPTER: {"org.bluez.Adapter1": {"Powered": ("b", False), "Discovering": ("b", False)}},
            ADAPTER + "/dev_1": {**device("Headset", True),
                                 "org.bluez.Battery1": {"Percentage": ("y", 70)}},
            ADAPTER + "/dev_2": device("Somebody else's", False)})

    def answer(self, message, name, path):
        if name in ("StartDiscovery", "StopDiscovery"):
            self.change(path, "org.bluez.Adapter1", Discovering=("b", name == "StartDiscovery"))
        elif name == "RegisterAgent":
            self.agent = DBusAddress(message.body[0], interface="org.bluez.Agent1",
                                     bus_name=message.header.fields[HeaderFields.sender])
        elif name == "Connect" and path in self.away:
            return new_error(message, "org.bluez.Error.Failed")
        elif name == "Connect":
            self.change(path, DEVICE, Connected=("b", True))
        elif name == "Pair":
            self.question = (path, message)
            self.bus.send(new_method_call(self.agent, "RequestConfirmation", "ou", (path, CODE)))
            return None
        return new_method_return(message)

    def come(self, path, strength=-50):
        """A device that was away is heard by the search."""
        self.away.discard(path)
        self.change(path, DEVICE, RSSI=("n", strength))

    def lose(self, path, reason):
        self.change(path, DEVICE, Connected=("b", False))
        self.bus.send(new_signal(DBusAddress(path, interface=DEVICE), "Disconnected", "ss",
                                 (f"org.bluez.Reason.{reason}", "")))

    def replied(self, message):
        path, pair = self.question
        if message.header.message_type == MessageType.error:
            self.bus.send(new_error(pair, "org.bluez.Error.AuthenticationRejected"))
            return
        self.bus.send(new_method_return(pair))
        self.change(path, DEVICE, Paired=("b", True))


class UPower(Service):
    PATH = "/org/freedesktop/UPower"

    def __init__(self, address, devices):
        self.devices = devices  # name: properties
        super().__init__(address, "org.freedesktop.UPower", {})

    def path(self, name):
        return f"{self.PATH}/devices/{name}"

    def answer(self, message, name, path):
        if name == "EnumerateDevices":
            return new_method_return(message, "ao", ([self.path(d) for d in self.devices],))
        if name == "GetAll":
            return new_method_return(message, "a{sv}", (self.devices[path.rsplit("/", 1)[1]],))
        return new_method_return(message)


def mouse(percent, **more):
    return {"Type": ("u", 5), "Model": ("s", "Test Mouse"), "Percentage": ("d", percent),
            "State": ("u", 2), "IsPresent": ("b", True), "PowerSupply": ("b", False), **more}


ACCOUNTS = "org.freedesktop.Accounts"
ACCOUNTS_PATH = "/org/freedesktop/Accounts"


def account(number, name, shown, administrator=False, **more):
    return {"Uid": ("t", number), "UserName": ("s", name), "RealName": ("s", shown),
            "AccountType": ("i", int(administrator)), "IconFile": ("s", ""), "SystemAccount": ("b", False), **more}


class AccountsService(Service):
    """Its users are only in here; those of the computer aren't touched."""
    PATH = ACCOUNTS_PATH

    def __init__(self, address, users, refuses=()):
        self.users = {self.path(u["Uid"][1]): u for u in users}
        self.refuses = refuses
        super().__init__(address, ACCOUNTS, {})

    @staticmethod
    def path(number):
        return f"{ACCOUNTS_PATH}/User{number}"

    def tell(self, name, path):
        self.bus.send(new_signal(DBusAddress(ACCOUNTS_PATH, interface=ACCOUNTS), name, "o", (path,)))

    def answer(self, message, name, path):
        if name in self.refuses:
            return new_error(message, ACCOUNTS + ".Error.PermissionDenied")
        if name == "ListCachedUsers":
            return new_method_return(message, "ao", (list(self.users),))
        if name == "GetAll":
            return new_method_return(message, "a{sv}", (self.users[path],))
        if name == "CreateUser":
            login, shown, kind = message.body
            made = self.path(4000 + len(self.users))
            self.users[made] = account(4000 + len(self.users), login, shown, kind == 1)
            self.tell("UserAdded", made)
            return new_method_return(message, "o", (made,))
        if name == "DeleteUser":
            gone = self.path(message.body[0])
            del self.users[gone]
            self.tell("UserDeleted", gone)
            return new_method_return(message)
        key, kind = {"SetRealName": ("RealName", "s"), "SetAccountType": ("AccountType", "i"),
                     "SetIconFile": ("IconFile", "s")}.get(name, (None, None))
        if key:
            self.users[path][key] = (kind, message.body[0])
            self.bus.send(new_signal(DBusAddress(path, interface=ACCOUNTS + ".User"), "Changed"))
        return new_method_return(message)


UDISKS = "org.freedesktop.UDisks2"
BLOCKS = "/org/freedesktop/UDisks2/block_devices/"
STICK, INSIDE, VAULT, VAULT_OPEN = (BLOCKS + name for name in ("sdz1", "sdy1", "sdx1", "dm_2d9"))
PASSPHRASE = "right one"


class Disks(Service):
    """A stick and the part of the system for starting it, and, for `more`, a
    disk in the computer and one that is encrypted. Disks are mounted at `places`."""

    def __init__(self, address, places, more=False):
        self.places = places
        drive = "/org/freedesktop/UDisks2/drives/Stick"
        objects = {drive: {f"{UDISKS}.Drive": {"Removable": ("b", True)}},
                   STICK: self.block("STICK", drive=drive),
                   BLOCKS + "sda1": self.block("BOOT", system=True, mounted="/boot")}
        if more:
            objects[INSIDE] = self.block("Music", system=True)
            objects[VAULT] = self.block("Vault", system=True, files=False)
            objects[VAULT][f"{UDISKS}.Encrypted"] = {"CleartextDevice": ("o", "/")}
        super().__init__(address, UDISKS, objects)

    @staticmethod
    def block(label, drive="/", system=False, mounted=None, files=True, container="/"):
        out = {f"{UDISKS}.Block": {
            "IdLabel": ("s", label), "IdUUID": ("s", f"uuid-{label}"), "Size": ("t", 16 * 10**9), "Drive": ("o", drive),
            "PreferredDevice": ("ay", b"/dev/sdz1\0"), "HintSystem": ("b", system), "CryptoBackingDevice": ("o", container)}}
        if files:
            out[f"{UDISKS}.Filesystem"] = {"MountPoints": ("aay", [mounted.encode() + b"\0"] if mounted else [])}
        return out

    def answer(self, message, name, path):
        if name == "Mount":
            place = str(self.places[path])
            self.change(path, f"{UDISKS}.Filesystem", MountPoints=("aay", [place.encode() + b"\0"]))
            return new_method_return(message, "s", (place,))
        if name == "Unmount":
            self.change(path, f"{UDISKS}.Filesystem", MountPoints=("aay", []))
        if name == "Unlock":
            if message.body[0] != PASSPHRASE:
                return new_error(message, f"{UDISKS}.Error.Failed")
            self.add(VAULT_OPEN, self.block("Secrets", container=VAULT))
            self.change(VAULT, f"{UDISKS}.Encrypted", CleartextDevice=("o", VAULT_OPEN))
            return new_method_return(message, "o", (VAULT_OPEN,))
        if name == "Lock":
            self.remove(VAULT_OPEN)
            self.change(VAULT, f"{UDISKS}.Encrypted", CleartextDevice=("o", "/"))
        return new_method_return(message)

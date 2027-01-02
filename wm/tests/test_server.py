# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""What depends on the X server: XPrism and XLibre, X.Org, namespaces."""

import os
import shutil
import subprocess
import sys

import pytest
from conftest import ROOT_COOKIE, SANDBOX_COOKIE, SCREEN, Server, Session, write_cookie
from Xlib import X, Xatom

WARNING_COLOR = 0xFFAD1F  # ReliefUI's status.warning

SANDBOXED_CLIENT = """
import sys, time
from Xlib import X, display
d = display.Display(sys.argv[1])
w = d.screen().root.create_window(0, 0, 400, 200, 0, X.CopyFromParent)
w.set_wm_name("confined")
w.map()
w.get_geometry()  # a round trip; the usual one is refused in a sandbox
print(w.id, flush=True)
time.sleep(60)
"""


def vendor(wm):
    return wm.dpy.display.info.vendor


def colour_visible(wm, colour, x, y, width, height):
    image = wm.root.get_image(x, y, width, height, 2, 0xFFFFFFFF)
    wanted = colour.to_bytes(3, "little")
    return any(image.data[i:i + 3] == wanted for i in range(0, len(image.data), 4))


def test_server_is_announced(wm):
    expected = {"XPrism": b"xprism recommended", "XLibre": b"xlibre recommended",
                "The X.Org Foundation": b"xorg discouraged"}
    assert wm.prop(wm.root, "_NEXOWM_SERVER") == expected.get(vendor(wm), b"other unknown")


def test_notice_only_on_xorg(wm):
    """The notice has a warning-coloured light in the bottom right corner."""
    area = (SCREEN[0] - 440, SCREEN[1] - 200, 30, 180)
    if "X.Org" not in vendor(wm):
        wm.window()
        assert not colour_visible(wm, WARNING_COLOR, *area)
        return
    wm.eventually(lambda: colour_visible(wm, WARNING_COLOR, *area), "the notice")
    wm.window(size=SCREEN)
    wm.settled()
    assert colour_visible(wm, WARNING_COLOR, *area), "a window must not cover it"
    dock = wm.root.create_window(0, SCREEN[1] - 150, SCREEN[0], 150, 0, X.CopyFromParent,
                                 background_pixel=0)
    dock.change_property(wm.atom("_NET_WM_WINDOW_TYPE"), Xatom.ATOM, 32,
                         [wm.atom("_NET_WM_WINDOW_TYPE_DOCK")])
    dock.change_property(wm.atom("_NET_WM_STRUT_PARTIAL"), Xatom.CARDINAL, 32,
                         [0, 0, 0, 150, 0, 0, 0, 0, 0, 0, 0, SCREEN[0] - 1])
    dock.map()
    wm.eventually(lambda: not colour_visible(wm, WARNING_COLOR, *area[:2], 30, 180)
                  and colour_visible(wm, WARNING_COLOR, area[0], area[1] - 150, 30, 180),
                  "the notice above the panel")
    wm.click(SCREEN[0] - 100, SCREEN[1] - 200)
    wm.eventually(lambda: not colour_visible(wm, WARNING_COLOR, *area), "the notice closed")


def test_sandboxed_window_is_marked(tmp_path):
    binary = os.environ.get("NEXOWM_TEST_XSERVER") or shutil.which("Xvfb")
    conf = tmp_path / "ns.conf"
    conf.write_text(f"auth MIT-MAGIC-COOKIE-1 {ROOT_COOKIE.hex()}\n"
                    f"namespace jail root\n  auth MIT-MAGIC-COOKIE-1 {SANDBOX_COOKIE.hex()}\n",
                    encoding="ascii")
    root_auth = write_cookie(tmp_path / "root.auth", ROOT_COOKIE)
    help_text = subprocess.run([binary, "-help"], capture_output=True, text=True, check=False)
    if "-namespace" not in help_text.stdout + help_text.stderr:
        pytest.skip("this X server has no namespaces")

    old_auth = os.environ.get("XAUTHORITY")
    server = Server(binary, ["-namespace", str(conf), "-auth", root_auth], tmp_path)
    number = server.display[1:]
    write_cookie(tmp_path / "root.auth", ROOT_COOKIE, number)
    jail_auth = write_cookie(tmp_path / "jail.auth", SANDBOX_COOKIE, number)
    client = None
    try:
        wm = Session(server, tmp_path, auth=root_auth)
        ordinary = wm.window("ordinary")
        client = subprocess.Popen(
            [sys.executable, "-c", SANDBOXED_CLIENT, server.display], text=True,
            stdout=subprocess.PIPE, env={**os.environ, "XAUTHORITY": jail_auth})
        confined = wm.dpy.create_resource_object("window", int(client.stdout.readline()))
        wm.eventually(lambda: wm.prop(confined, "_NEXOWM_SANDBOX") == b"jail", "the mark")
        wm.eventually(lambda: wm.visible(confined), "the confined window")
        x, y, width, _ = wm.frame_rect(confined)
        wm.eventually(lambda: colour_visible(wm, WARNING_COLOR, x, y, width, 30),
                      "the tag in the title bar")
        assert wm.prop(ordinary, "_NEXOWM_SANDBOX") is None
        wm.close()
    finally:
        if client:
            client.kill()
            client.wait(10)
        server.stop()
        if old_auth is None:
            os.environ.pop("XAUTHORITY", None)
        else:
            os.environ["XAUTHORITY"] = old_auth

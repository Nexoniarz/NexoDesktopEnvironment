# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""One bad client must not take the desktop down."""

import random
import re
import signal
import time
from pathlib import Path

from Xlib import X, Xatom
from Xlib.protocol import event

EXTREMES = [0, 1, 0x7FFF, 0x8000, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF]
WINDOW_PROPERTIES = [
    ("WM_NORMAL_HINTS", "WM_SIZE_HINTS", 18), ("WM_HINTS", "WM_HINTS", 9),
    ("WM_TRANSIENT_FOR", "WINDOW", 1), ("WM_PROTOCOLS", "ATOM", 4),
    ("_MOTIF_WM_HINTS", "_MOTIF_WM_HINTS", 5), ("_GTK_FRAME_EXTENTS", "CARDINAL", 4),
    ("_NET_WM_STRUT_PARTIAL", "CARDINAL", 12), ("_NET_WM_STRUT", "CARDINAL", 4),
    ("_NET_WM_STATE", "ATOM", 6), ("_NET_WM_DESKTOP", "CARDINAL", 1),
    ("_NET_WM_USER_TIME", "CARDINAL", 1), ("_NET_WM_USER_TIME_WINDOW", "WINDOW", 1),
    ("_NET_WM_WINDOW_TYPE", "ATOM", 3), ("WM_STATE", "WM_STATE", 2),
]
MESSAGES = ["_NET_CURRENT_DESKTOP", "_NET_NUMBER_OF_DESKTOPS", "_NET_SHOWING_DESKTOP",
            "_NET_REQUEST_FRAME_EXTENTS", "_NET_ACTIVE_WINDOW", "WM_CHANGE_STATE",
            "_NET_WM_DESKTOP", "_NET_WM_STATE", "_NET_WM_MOVERESIZE", "_NET_MOVERESIZE_WINDOW"]


def still_works(wm):
    w = wm.window("sane")
    wm.message(w, "_NET_ACTIVE_WINDOW", 2)
    wm.eventually(lambda: wm.active() == w.id, "a sane window to work")


def test_transient_loop(wm):
    a, b = wm.window("a"), wm.window("b")
    a.set_wm_transient_for(b)
    b.set_wm_transient_for(a)
    c = wm.window("c")
    c.set_wm_transient_for(c)
    for w in (a, b, c):
        wm.message(w, "_NET_ACTIVE_WINDOW", 2)
    still_works(wm)


def test_deep_and_wide_transients(wm):
    chain = [wm.window("0", wait=False)]
    for i in range(1, 40):
        parent = chain[-1] if i % 2 else chain[0]
        chain.append(wm.window(str(i), wait=False, setup=lambda w: w.set_wm_transient_for(parent)))
    for w in chain[::7]:
        wm.message(w, "_NET_ACTIVE_WINDOW", 2)
    wm.eventually(lambda: sorted(wm.stacking()) == sorted(w.id for w in chain), "all of them")


def test_huge_window_costs_little(wm):
    """32767 x 32767 pixels in a buffer would be 4 GB of the server's memory."""
    w = wm.window()
    start = time.monotonic()
    for i in range(20):
        w.configure(width=32767, height=32767 - i)
        w.set_wm_name(str(i))
        wm.settled()
    assert time.monotonic() - start < 2
    status = Path(f"/proc/{wm.server.process.pid}/status")
    if status.exists():
        peak = int(re.search(r"VmHWM:\s+(\d+)", status.read_text(encoding="ascii")).group(1))
        assert peak < 500_000, f"the server needed {peak} kB"


def test_titles(wm):
    w = wm.window()
    name, utf8 = wm.atom("_NET_WM_NAME"), wm.atom("UTF8_STRING")
    for data in (b"\xff\xfe\x80broken", b"", b"\0\0", "\u202e\u0641 \U0001F600".encode(),
                 b"line\nbreak\r\t", b"x" * 200_000, "ą".encode() * 5000):
        w.change_property(name, utf8, 8, data)
    w.change_property(name, Xatom.CARDINAL, 32, [1, 2, 3])
    still_works(wm)


def test_icons(wm):
    w = wm.window()
    icon = wm.atom("_NET_WM_ICON")
    for data in ([], [16], [16, 16], [16, 16, 1, 2], [0, 0], [0xFFFFFFFF, 0xFFFFFFFF, 1],
                 [65536, 65536, 1], [1, 1, 0], [1, 1024] + [0xFF112233] * 1024,
                 [2, 2] + [0x80FFFFFF] * 4 + [1024, 1024, 5]):
        w.change_property(icon, Xatom.CARDINAL, 32, data)
        wm.settled()
    w.change_property(icon, wm.atom("UTF8_STRING"), 8, b"picture")
    still_works(wm)


def test_windows_that_vanish_at_once(wm):
    for i in range(150):
        w = wm.window(str(i), wait=False)
        if i % 3 == 0:
            w.unmap()
        w.destroy()
    wm.eventually(lambda: wm.prop(wm.root, "_NET_CLIENT_LIST") == [], "no window left")
    still_works(wm)


def test_random_properties_and_messages(wm):
    seed = random.SystemRandom().randrange(1 << 32)
    print(f"seed {seed}")  # pytest shows it when the test fails
    rng = random.Random(seed)
    windows = [wm.window(str(i), wait=False) for i in range(6)]
    atoms = [wm.atom(n) for n, _, _ in WINDOW_PROPERTIES] + [
        wm.atom("_NET_WM_STATE_" + s) for s in ("FULLSCREEN", "MAXIMIZED_HORZ", "MAXIMIZED_VERT",
                                                "ABOVE", "BELOW", "STICKY", "HIDDEN", "MODAL")] + [
        wm.atom("_NET_WM_WINDOW_TYPE_" + s) for s in ("DOCK", "DESKTOP", "DIALOG", "SPLASH")]

    def value():
        return rng.choice([rng.choice(EXTREMES), rng.randrange(2000), rng.choice(atoms),
                           rng.choice(windows).id])

    for step in range(1500):
        w = rng.choice(windows)
        kind = rng.randrange(10)
        if kind < 5:
            name, type_, count = rng.choice(WINDOW_PROPERTIES)
            n = rng.choice([count, count, rng.randrange(count + 3)])
            w.change_property(wm.atom(name), wm.atom(type_), 32, [value() for _ in range(n)])
        elif kind < 8:
            wm.root.send_event(
                event.ClientMessage(
                    window=rng.choice([w, w, wm.root]), client_type=wm.atom(rng.choice(MESSAGES)),
                    data=(32, [value() for _ in range(5)])),
                event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
        elif kind == 8:
            w.configure(x=rng.randrange(-32768, 32768), y=rng.randrange(-32768, 32768),
                        width=rng.choice([1, 300, 32767, 65535]),
                        height=rng.choice([1, 300, 32767, 65535]))
        else:
            rng.choice([w.map, w.unmap])()
        if step % 100 == 0:
            wm.dpy.sync()
            assert wm.wm.poll() is None, f"nexowm ended:\n{wm.output()}"
    for w in windows:
        w.destroy()
    wm.message(wm.root, "_NET_SHOWING_DESKTOP", 0)
    still_works(wm)


def test_new_window_with_the_id_of_the_last_one(wm):
    """What we ask for the old window must not leave the new one without a frame."""
    old = wm.window("old")
    wm.message(old, "WM_CHANGE_STATE", 3)
    wm.eventually(lambda: not wm.visible(old), "minimized")
    wm.wm.send_signal(signal.SIGSTOP)  # as if it were busy, so it learns all this at once
    try:
        wm.message(old, "_NET_ACTIVE_WINDOW", 2)
        old.destroy()
        w = wm.root.create_window(50, 50, 200, 100, 0, X.CopyFromParent)
        assert w.id == old.id, "the ID has to be used again for this test"
        wm.dpy.sync()
    finally:
        wm.wm.send_signal(signal.SIGCONT)
    wm.settled()
    w.map()
    wm.eventually(lambda: wm.prop(wm.root, "_NET_CLIENT_LIST") == [w.id], "the new window managed")

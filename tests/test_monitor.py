# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The task manager.

It shows the processes of the whole computer, also those of the session in use. So nothing is ended here
before the only line in the list is one that this test has started, with a name nobody else has.
"""

import os
import shutil
import signal
import time
import uuid
from pathlib import Path

import pytest
from conftest import Desktop, wait_for

HANGS = """
import signal, sys, time
from Xlib import X, display
d = display.Display()
w = d.screen().root.create_window(0, 0, 200, 100, 0, X.CopyFromParent)
w.set_wm_class(sys.argv[1], sys.argv[1])
w.set_wm_protocols([d.intern_atom("WM_DELETE_WINDOW"), d.intern_atom("_NET_WM_PING")])
w.map()
d.sync()
if sys.argv[2] == "hangs":
    time.sleep(600)
while True:
    e = d.next_event()
    if e.type == X.ClientMessage and e.data[1][0] == d.intern_atom("WM_DELETE_WINDOW"):
        sys.exit(0)
    if e.type == X.ClientMessage and e.data[1][0] == d.intern_atom("_NET_WM_PING"):
        root = d.screen().root
        from Xlib.protocol import event
        root.send_event(event.ClientMessage(window=root, client_type=e.client_type, data=e.data),
                        event_mask=X.SubstructureNotifyMask | X.SubstructureRedirectMask)
        d.flush()
"""


@pytest.fixture
def desk(tmp_path):
    d = Desktop(tmp_path, env={"XDG_DATA_HOME": str(tmp_path / "data"), "XDG_DATA_DIRS": str(tmp_path / "none"),
                               "NTK_RELIEF_THEME": "dark"})
    d.name = "t" + uuid.uuid4().hex[:10]
    yield d
    d.close()


def start(d):
    before = d.prop(d.root, "_NET_CLIENT_LIST") or []
    d.program = d.start([os.environ["NEXO_MONITOR"]])
    window = wait_for(lambda: [w for w in d.prop(d.root, "_NET_CLIENT_LIST") or [] if w not in before], "the window")[0]
    wait_for(lambda: d.active() == window, "it has the keyboard")
    d.window = d.dpy.create_resource_object("window", window)


def colour(d, x, y):
    p = d.window.translate_coords(d.root, 0, 0)
    return next(iter(d.pixels(-p.x + x, -p.y + y, 1, 1)))


def choose_only(d, program):
    """Looks for the unique name, and chooses the line below the only heading."""
    d.keys("Control_L", "f")
    for letter in d.name:
        d.type_key(letter)
    # The third line would have the name of a second process: its colour is the ground's all along.
    p = d.window.translate_coords(d.root, 0, 0)
    left, top = -p.x + 190, -p.y + 56 + 52
    wait_for(lambda: len(d.pixels(left + 20, top + 32, 120, 32)) > 1 and len(d.pixels(left + 20, top + 64, 120, 200)) == 1,
             "only one line")
    d.click(left + 100, top + 48)
    wait_for(lambda: colour(d, 191, 56 + 52 + 48) != colour(d, 191, 56 + 52 + 90), "it is chosen")
    assert program.poll() is None


def sleeper(d, ignores=False):
    """A process without a window."""
    program = d.tmp_path / d.name
    shutil.copy(shutil.which("bash"), program)
    text = "trap '' TERM; " if ignores else ""
    return d.start([str(program), "-c", text + "while :; do sleep 0.5; done"])


def test_ends_a_process(desk):
    program = sleeper(desk)
    start(desk)
    choose_only(desk, program)
    desk.type_key("Delete")
    assert program.wait(5) == -signal.SIGTERM


def test_force_when_it_does_not_end(desk):
    program = sleeper(desk, ignores=True)
    start(desk)
    choose_only(desk, program)
    desk.type_key("Delete")
    g, p = desk.window.get_geometry(), desk.window.translate_coords(desk.root, 0, 0)
    plain = colour(desk, 200, g.height - 8)
    wait_for(lambda: colour(desk, 200, g.height - 8) != plain, "it says that it doesn't end", 12)
    assert program.poll() is None
    desk.click(-p.x + g.width - 200, -p.y + g.height - 26)
    assert program.wait(5) == -signal.SIGKILL


def test_closes_windows_first(desk):
    program = desk.start(["python3", "-c", HANGS, desk.name, "answers"])
    wait_for(lambda: desk.prop(desk.root, "_NET_CLIENT_LIST"), "its window")
    start(desk)
    choose_only(desk, program)
    desk.type_key("Delete")
    assert program.wait(5) == 0, "it ended by itself, as with its button"


def test_sees_what_hangs(desk):
    program = desk.start(["python3", "-c", HANGS, desk.name, "hangs"])
    wait_for(lambda: desk.prop(desk.root, "_NET_CLIENT_LIST"), "its window")
    start(desk)
    choose_only(desk, program)
    g, p = desk.window.get_geometry(), desk.window.translate_coords(desk.root, 0, 0)
    state = (-p.x + g.width - 14 - 550 + 5, -p.y + 56 + 52 + 32, 120, 32)
    ground = desk.pixels(*state)
    wait_for(lambda: desk.pixels(*state) != ground, "the state says something", 12)
    assert program.poll() is None


def test_details_with_long_commands(desk):
    """Browsers have commands of thousands of letters. The list is drawn for each line that the pointer comes to."""
    program = desk.tmp_path / desk.name
    shutil.copy(shutil.which("bash"), program)
    lines = 25
    sleepers = [desk.start([str(program), "-c", "while :; do sleep 0.5; done", *["0" * 99] * 35]) for _ in range(lines)]
    start(desk)
    desk.keys("Control_L", "3")
    desk.keys("Control_L", "f")
    desk.type(desk.name)
    time.sleep(1)  # it is read again each second
    where = desk.window.translate_coords(desk.root, 0, 0)
    size = desk.window.get_geometry()

    def used():
        fields = Path(f"/proc/{desk.program.pid}/stat").read_text(encoding="utf-8").rsplit(")", 1)[1].split()
        return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")
    before, rounds = used(), 4
    for _ in range(rounds):
        for y in range(150, size.height - 40, 32):
            desk.move(-where.x + size.width // 2, -where.y + y)
            time.sleep(0.02)
    time.sleep(1)
    taken = used() - before
    assert all(s.poll() is None for s in sleepers)
    assert taken < 1.2, "it is busy with the commands"


def test_pages_and_options(desk):
    start(desk)
    config = desk.tmp_path / "nexo" / "monitor.conf"
    desk.keys("Control_L", "3")
    p = desk.window.translate_coords(desk.root, 0, 0)
    desk.click(-p.x + desk.window.get_geometry().width - 60, -p.y + 56 + 30)
    wait_for(lambda: config.exists() and "page=2\n" in config.read_text(encoding="utf-8"), "the page is kept")
    desk.keys("Control_L", "2")
    g = desk.window.get_geometry()
    wait_for(lambda: "page=1\n" in config.read_text(encoding="utf-8"), "the other page")

    def each():  # the key comes with the second look at the processors
        desk.click(-p.x + g.width - 90, -p.y + 56 + 24)
        time.sleep(0.3)
        return "each-processor=1" in config.read_text(encoding="utf-8")
    wait_for(each, "a curve for each processor")
    desk.keys("Control_L", "w")
    assert desk.program.wait(5) == 0


def test_the_list_stays_when_the_window_grows(desk):
    start(desk)
    desk.keys("Control_L", "2")
    first = (30, 56 + 6 + 10, 90, 48)  # the first card, from the window's corner
    p = desk.window.translate_coords(desk.root, 0, 0)

    def colours():  # its title and curve are there, and not the ground
        return len(desk.pixels(-p.x + first[0], -p.y + first[1], *first[2:]))
    wait_for(lambda: colours() > 2, "the processor")
    g = desk.window.get_geometry()

    def top():
        """How far down the first card, the chosen one, begins."""
        ground = desk.pixels(-p.x + 2, -p.y + g.height // 2, 1, 1)
        return next(y for y in range(200) if desk.pixels(-p.x + 14, -p.y + 40 + y, 1, 1) != ground)
    before = top()
    for step in range(1, 13):
        desk.window.configure(width=g.width + 4 * step, height=g.height + 2 * step)
        desk.dpy.sync()
        time.sleep(0.05)
    wait_for(lambda: desk.window.get_geometry().width == g.width + 48, "the larger window")
    desk.settled_pixels(-p.x, -p.y + 40, 20, 200)
    p = desk.window.translate_coords(desk.root, 0, 0)
    assert top() == before


def test_broken_options(desk):
    (desk.tmp_path / "nexo" / "monitor.conf").write_text("page=99\nsort=-4\nevery=1\ndown=x\n=\n", encoding="utf-8")
    start(desk)
    desk.keys("Control_L", "w")
    assert desk.program.wait(5) == 0

# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The whole desktop, as a display manager starts it."""

import os
import signal
import socket
import stat
import subprocess
from pathlib import Path

import pytest
from conftest import SCREEN, TIMEOUT, Desktop, wait_for
from test_taskbar import menus

PARTS = {"nexowm": "NEXOWM", "nexo-compositor": "NEXO_COMPOSITOR",
         "nexo-settingsd": "NEXO_SETTINGSD", "nexo-clipboard": "NEXO_CLIPBOARD", "nexo-desktop": "NEXO_DESKTOP",
         "nexo-taskbar": "NEXO_TASKBAR", "nexo-notify": "NEXO_NOTIFY"}


def script(path, text):
    path.write_text(f"#!/bin/sh\n{text}\n", encoding="utf-8")
    path.chmod(path.stat().st_mode | stat.S_IXUSR)


@pytest.fixture
def desk(tmp_path):
    programs = tmp_path / "bin"
    programs.mkdir()
    for name, variable in PARTS.items():
        # Each start is written down with its process ID.
        script(programs / name, f'echo $$ >> "{tmp_path}/{name}.pids"\nexec "{os.environ[variable]}"')
    d = Desktop(tmp_path, env={
        "PATH": f"{programs}:{os.environ['PATH']}", "XDG_CONFIG_DIRS": "/nonexistent",
        "XDG_DATA_DIRS": "/nonexistent", "NTK_RELIEF_THEME": "dark"}, manager=False)
    d.programs = programs
    yield d
    d.close()


def pids(d, name):
    file = d.tmp_path / f"{name}.pids"
    return [int(p) for p in file.read_text(encoding="ascii").split()] if file.exists() else []


def start(d):
    d.program = d.start([os.environ["NEXO_SESSION"]])


def ready(d):
    wait_for(lambda: (d.prop(d.root, "_NET_WORKAREA") or [0] * 4)[3] in range(1, SCREEN[1]),
             "the taskbar")
    wait_for(lambda: d.pixels(SCREEN[0] - 1, 0, 1, 1) != {"000000"}, "the desktop")
    wait_for(d.has_owner, "nexo-notify")
    wait_for(lambda: d.dpy.get_selection_owner(d.dpy.intern_atom("_NET_WM_CM_S0")) != 0, "nexo-compositor")
    wait_for(lambda: d.setting("NightLight") is not None, "nexo-settingsd")


def running(pid):
    try:
        return Path(f"/proc/{pid}/stat").read_text(encoding="utf-8").split(")")[-1].split()[0] != "Z"
    except FileNotFoundError:
        return False


def test_starts_and_ends(desk):
    folder = desk.tmp_path / "autostart"
    folder.mkdir()
    said = desk.tmp_path / "said"
    (folder / "one.desktop").write_text(
        "[Desktop Entry]\nType=Application\nName=One\nOnlyShowIn=NDE;\n"
        f"Exec=sh -c \"echo \\$XDG_CURRENT_DESKTOP >> {said}\"\n", encoding="utf-8")
    start(desk)
    ready(desk)
    wait_for(lambda: said.exists() and said.read_text(encoding="utf-8") == "NDE\n", "autostart")
    everyone = [pids(desk, name) for name in PARTS]
    assert all(len(p) == 1 for p in everyone), "each once"
    desk.program.send_signal(signal.SIGTERM)
    assert desk.program.wait(TIMEOUT) == 0
    assert not any(running(p) for [p] in everyone), "nothing stays behind"


def test_stays_with_x11(desk):
    """A bridge for Wayland's programs has the socket that toolkits try by themselves."""
    for name in ("NTK_BACKEND", "GDK_BACKEND"):
        desk.env.pop(name, None)
    with socket.socket(socket.AF_UNIX) as bridge:
        bridge.bind(str(desk.sockets / "wayland-0"))
        bridge.listen()
        desk.env["XDG_RUNTIME_DIR"] = str(desk.sockets)
        start(desk)
        ready(desk)
        bridge.setblocking(False)
        with pytest.raises(BlockingIOError):
            bridge.accept()
    environment = Path(f"/proc/{pids(desk, 'nexo-taskbar')[0]}/environ").read_text(encoding="utf-8").split("\0")
    assert "NTK_BACKEND=x11" in environment and "GDK_BACKEND=x11,wayland" in environment


def test_crashed_parts_come_back(desk):
    start(desk)
    ready(desk)
    window = desk.window()
    for name in ("nexo-taskbar", "nexowm"):
        os.kill(pids(desk, name)[0], signal.SIGKILL)
        wait_for(lambda n=name: len(pids(desk, n)) == 2, f"{name} again")
    ready(desk)
    wait_for(lambda: window.id in (desk.prop(desk.root, "_NET_CLIENT_LIST") or []),
             "the programs are still there")
    assert desk.program.poll() is None


def test_updated_parts_start_again(desk):
    """An update puts other programs in their places: they run without logging in again."""
    start(desk)
    ready(desk)
    window = desk.window()
    before = {name: pids(desk, name) for name in PARTS}
    for name in ("nexo-taskbar", "nexowm", "nexo-clipboard"):
        file, new = desk.programs / name, desk.tmp_path / f"new-{name}"
        script(new, file.read_text(encoding="utf-8").split("\n", 1)[1])
        new.replace(file)
    for name in ("nexo-taskbar", "nexowm"):
        wait_for(lambda n=name: len(pids(desk, n)) == 2, f"the new {name}", 4 * TIMEOUT)
    ready(desk)
    wait_for(lambda: window.id in (desk.prop(desk.root, "_NET_CLIENT_LIST") or []), "the programs are still there")
    for name in ("nexo-clipboard", "nexo-desktop", "nexo-notify"):
        assert pids(desk, name) == before[name] and running(before[name][0]), f"{name} went on"


def test_log_out_from_the_panel(desk):
    start(desk)
    ready(desk)
    desk.settled_pixels(0, SCREEN[1] - 48, SCREEN[0], 48)
    taskbar = pids(desk, "nexo-taskbar")[0]
    # Without logind the menu of the start button ends with this one.
    desk.click(28, SCREEN[1] - 24, number=3)
    # The compositor's own window is there too, and perhaps the menu's shadow.
    def smallest():
        return min(menus(desk), key=lambda place: place[2] * place[3], default=(0, 0, SCREEN[0], 0))
    wait_for(lambda: smallest()[2] < SCREEN[0] // 2, "the menu")
    desk.settled_pixels(0, 0, SCREEN[0] // 2, SCREEN[1])
    x, y, w, h = smallest()
    desk.click(x + 40, y + h - 14)

    def question():
        for i in desk.prop(desk.root, "_NET_CLIENT_LIST") or []:
            window = desk.dpy.create_resource_object("window", i)
            leader = window.get_wm_transient_for()
            g = window.get_geometry()
            if (leader or window.get_wm_normal_hints()) and 150 < g.width < 900 and g.height < 400:
                return window
        return None
    wait_for(question, "the question")
    assert running(taskbar), "not without asking"
    desk.type_key("Return")
    wait_for(lambda: desk.program.poll() is not None, "the end")
    assert desk.program.returncode == 0


def test_hopeless_window_manager(desk):
    script(desk.programs / "nexowm", f"echo $$ >> {desk.tmp_path}/tries; exit 3")
    start(desk)
    # It has waited for the window manager for its longest time then.
    wait_for(lambda: desk.program.poll() is not None, "giving up", timeout=12)
    assert desk.program.returncode == 1
    assert len((desk.tmp_path / "tries").read_text(encoding="ascii").split()) == 5
    assert "keeps crashing" in desk.output()
    desk.program = None


def test_hopeless_or_missing_part(desk):
    script(desk.programs / "nexo-notify", f"echo $$ >> {desk.tmp_path}/tries; exit 3")
    (desk.programs / "nexo-desktop").unlink()
    start(desk)
    wait_for(lambda: "nexo-notify keeps crashing" in desk.output(), "giving that one up")
    wait_for(lambda: "cannot start nexo-desktop" in desk.output(), "a word about the missing one")
    wait_for(lambda: desk.setting("NightLight") is not None, "nexo-settingsd")
    assert desk.program.poll() is None, "the session goes on"


def test_leaves_other_desktops_alone(desk):
    manager = desk.start([os.environ["NEXOWM"]])
    wait_for(lambda: desk.prop(desk.root, "_NET_SUPPORTING_WM_CHECK"), "the window manager")
    run = subprocess.run([os.environ["NEXO_SESSION"]], env=desk.env, capture_output=True, text=True,
                         timeout=TIMEOUT, check=False)
    assert run.returncode == 1 and "another desktop" in run.stderr
    assert manager.poll() is None and not pids(desk, "nexo-taskbar")


def test_ends_with_the_x_server(desk):
    start(desk)
    ready(desk)
    everyone = [pids(desk, name)[0] for name in PARTS]
    desk.processes[0].terminate()
    assert desk.program.wait(TIMEOUT) == 0
    assert not any(running(p) for p in everyone)

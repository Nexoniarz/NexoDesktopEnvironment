# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The search on Start: files, and programs that Flatpak could install."""

import time

import pytest
from conftest import SCREEN, wait_for
from test_taskbar import START, bar, leave_the_bar, start_open, still_menus  # noqa: F401
from Xlib import error

LEFT, TOP, ROW = 64 + 60, 128, 48

FLATPAK = """#!/bin/sh
echo "$*" >> "$HOME/flatpak-asked"
case "$1" in
  search)
    [ "$5" = boom ] && { echo "No matches found"; exit 0; }
    printf 'org.test.Zoom\\tZoom\\tLooks closely\\t2.0\\tstable\\ttesthub\\n'
    printf -- '--evil\\tEvil\\tx\\t1\\tstable\\ttesthub\\n'
    printf 'org.test.Bad\\tBad\\tx\\t1\\tstable\\t--user\\n';;
  remote-info|info) printf '\\nZoom - Looks closely\\n\\n       Version: 2.0\\n Download Size: 3.5 MB\\n';;
  install)
    echo "Installing org.test.Zoom"
    while [ ! -e "$HOME/go" ]; do sleep 0.05; done
    [ -e "$HOME/fail" ] && { echo "error: no room" >&2; exit 1; }
    printf '[Desktop Entry]\\nType=Application\\nName=Zoom\\nExec=flatpak run org.test.Zoom\\n' \\
      > "$XDG_DATA_HOME/applications/org.test.Zoom.desktop";;
  uninstall) rm "$XDG_DATA_HOME/applications/org.test.Zoom.desktop";;
esac
"""


@pytest.fixture
def start(bar):  # noqa: F811
    tool = bar.tmp_path / "bin/flatpak"
    tool.parent.mkdir(exist_ok=True)
    tool.write_text(FLATPAK, encoding="utf-8")
    tool.chmod(0o755)
    opener = bar.tmp_path / "share/applications/opener.desktop"
    script = tool.parent / "opener"
    script.write_text(f'#!/bin/sh\necho "$1" >> "{bar.tmp_path}/opened"\n', encoding="utf-8")
    script.chmod(0o755)
    opener.write_text(f"[Desktop Entry]\nType=Application\nName=Opener\nExec={script} %f\n"
                      "MimeType=text/plain;inode/directory;\nNoDisplay=true\n", encoding="utf-8")
    (bar.tmp_path / "share/applications/mimeapps.list").write_text(
        "[Default Applications]\ntext/plain=opener.desktop\ninode/directory=opener.desktop\n", encoding="utf-8")
    (bar.tmp_path / "share/mime").mkdir()
    (bar.tmp_path / "share/mime/globs2").write_text("50:text/plain:*.txt\n", encoding="utf-8")
    bar.program.terminate()
    bar.stop(bar.program)
    bar.env["PATH"] = f"{tool.parent}:{bar.env['PATH']}"
    bar.start_taskbar()
    return bar


def search(d, text):
    d.click(*START)
    leave_the_bar(d)
    wait_for(lambda: start_open(d), "the start screen")
    d.settled_pixels(0, 0, *SCREEN)
    d.type(text)


def asked(d):
    file = d.tmp_path / "flatpak-asked"
    return file.read_text(encoding="utf-8").splitlines() if file.exists() else []


def opened(d):
    file = d.tmp_path / "opened"
    return file.read_text(encoding="utf-8").splitlines() if file.exists() else []


def test_files(start):
    """The best name first, nothing hidden; a click opens it, the menu its folder."""
    for name in ("deep/er/my zebra.txt", "zebra.txt", ".hidden/zebra.txt", "deep/zebracrossing.txt"):
        file = start.tmp_path / name
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text("", encoding="utf-8")
    search(start, "zebra")
    time.sleep(0.6)
    start.settled_pixels(0, 0, *SCREEN)
    start.click(LEFT, TOP + 40 + ROW // 2)
    wait_for(lambda: opened(start), "the file")
    assert opened(start) == [str(start.tmp_path / "zebra.txt")]
    assert not start_open(start)
    search(start, "zebra")
    time.sleep(0.6)
    start.settled_pixels(0, 0, *SCREEN)
    start.click(LEFT, TOP + 40 + 2 * ROW + ROW // 2, number=3)
    x, y, w, h = still_menus(start, 1)[0]
    start.click(x + w // 2, y + h * 3 // 4)
    wait_for(lambda: opened(start)[1:] == [str(start.tmp_path / "deep/er")], "its folder, and the hidden one isn't there")


def small(d):
    """Windows other than the start screen and the taskbar."""
    found = []
    for number in d.prop(d.root, "_NET_CLIENT_LIST") or []:
        window = d.dpy.create_resource_object("window", number)
        try:
            if window.get_geometry().width < SCREEN[0]:
                found.append(window)
        except error.XError:
            pass  # it has gone
    return found


def open_window(d):
    search(d, "zoom")
    wait_for(lambda: asked(d), "Flatpak")
    time.sleep(0.3)
    d.settled_pixels(0, 0, *SCREEN)
    d.click(LEFT, TOP + 40 + ROW // 2)
    window = wait_for(lambda: small(d), "its window")[0]
    d.settled_pixels(0, 0, *SCREEN)
    at, size = window.translate_coords(d.root, 0, 0), window.get_geometry()
    return -at.x + size.width - 20, -at.y + size.height - 20 - 18


def test_install_and_remove(start):
    right, y = open_window(start)
    assert asked(start)[0].endswith("-- zoom")
    assert any("remote-info testhub org.test.Zoom//stable" in line for line in asked(start))
    start.click(right - 140 - 60, y)
    wait_for(lambda: "install --noninteractive -y testhub org.test.Zoom//stable" in asked(start), "the installation")
    (start.tmp_path / "go").touch()
    entry = start.tmp_path / "share/applications/org.test.Zoom.desktop"
    wait_for(entry.exists, "the program")
    time.sleep(0.3)
    start.settled_pixels(0, 0, *SCREEN)
    start.click(right - 140 - 60, y)  # remove it
    wait_for(lambda: len(small(start)) == 2, "the question")
    start.settled_pixels(0, 0, *SCREEN)
    assert entry.exists(), "not without asking"
    start.type_key("Return")
    wait_for(lambda: not entry.exists(), "removed")


def test_installation_that_fails_or_is_stopped(start):
    (start.tmp_path / "fail").touch()
    right, y = open_window(start)
    start.click(right - 140 - 60, y)
    wait_for(lambda: any(line.startswith("install") for line in asked(start)), "the installation")
    start.settled_pixels(right - 130, y - 18, 130, 36)
    start.click(right - 60, y)  # stop
    time.sleep(0.3)
    (start.tmp_path / "go").touch()
    start.click(right - 140 - 60, y)
    wait_for(lambda: sum(line.startswith("install") for line in asked(start)) == 2, "once more")
    time.sleep(0.3)
    start.click(right - 60, y)  # close
    wait_for(lambda: not small(start), "closed")
    assert not (start.tmp_path / "share/applications/org.test.Zoom.desktop").exists()


def test_words_with_signs(start):
    """What is typed is never an option or a command."""
    search(start, "--user;ls")
    wait_for(lambda: asked(start), "Flatpak")
    assert asked(start)[0].endswith("-- --user;ls")


def test_switched_off(start):
    start.start_settings()
    start.setting("StartStore", ("b", False))
    start.setting("StartFiles", ("b", False))
    (start.tmp_path / "zoom.txt").write_text("", encoding="utf-8")
    time.sleep(0.3)
    search(start, "zoom")
    time.sleep(0.8)
    assert not asked(start)
    start.click(LEFT, TOP + 40 + ROW // 2)
    time.sleep(0.3)
    assert not opened(start) and start_open(start)

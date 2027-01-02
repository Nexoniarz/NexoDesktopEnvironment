# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""Every program has its logo in its title bar, whatever icon theme there is."""

import os

import pytest
from conftest import Desktop, wait_for
from Xlib import X


@pytest.mark.parametrize("program", ["SETTINGS", "FILES", "TERMINAL", "VIEWER", "MONITOR", "CALCULATOR"])
def test_logo_without_a_theme(tmp_path, program):
    d = Desktop(tmp_path, env={"XDG_DATA_HOME": str(tmp_path / "data"), "XDG_DATA_DIRS": str(tmp_path / "none"), "NTK_ICON_THEME": "none"})
    try:
        d.start([os.environ[f"NEXO_{program}"]])
        window = d.dpy.create_resource_object("window", wait_for(lambda: d.prop(d.root, "_NET_CLIENT_LIST"), "the window")[0])
        icon = wait_for(lambda: window.get_full_property(d.dpy.intern_atom("_NET_WM_ICON"), X.AnyPropertyType), "a logo").value
        width, height = icon[:2]
        assert width == height == 24
        assert icon[2] >> 24 == 0 and icon[2 + 12 * 24 + 4] >> 24 == 0xFF, "a shape with round corners"
    finally:
        d.close()

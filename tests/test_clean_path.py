# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The tests must not find an NDE that is installed on this computer."""

import os
import shutil

from clean_path import path_without_nde


def test_installed_nde_is_hidden(tmp_path):
    installed, other, place = (tmp_path / name for name in ("installed", "other", "place"))
    for folder in (installed, other, place):
        folder.mkdir()
    for program in (installed / "nexo-lock", installed / "nexowm", installed / "tool", other / "more"):
        program.write_text("#!/bin/sh\n", encoding="utf-8")
        program.chmod(0o755)
    path = path_without_nde(os.pathsep.join(map(str, (installed, other))), place)
    assert shutil.which("nexo-lock", path=path) is None, "it would lock the real session"
    assert shutil.which("nexowm", path=path) is None
    assert shutil.which("tool", path=path), "what is beside NDE has to stay"
    assert shutil.which("more", path=path) == str(other / "more")


def test_this_computer_is_hidden():
    assert shutil.which("nexo-lock") is None, "it would lock the real session"

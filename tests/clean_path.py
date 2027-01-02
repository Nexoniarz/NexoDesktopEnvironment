# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""Hides an NDE that is installed on this computer from the programs under test.

They run others by name, and an installed nexo-lock finds the login manager by a
fixed path: it would lock the session of whoever runs the tests.
"""

import atexit
import os
import shutil
import tempfile
from pathlib import Path


def path_without_nde(path, place):
    """`path` with folders that hold NDE replaced by links, in `place`, to all else in them."""
    out = []
    for number, folder in enumerate(filter(None, path.split(os.pathsep))):
        if any(Path(folder).glob("nexo*")):
            links = Path(place) / str(number)
            links.mkdir()
            for program in Path(folder).iterdir():
                if not program.name.startswith("nexo"):
                    (links / program.name).symlink_to(program)
            folder = str(links)
        out.append(folder)
    return os.pathsep.join(out)


def hide_installed_nde():
    place = tempfile.mkdtemp(prefix="nde-path-")
    os.chmod(place, 0o755)  # the login screen runs as somebody else
    atexit.register(shutil.rmtree, place, ignore_errors=True)
    os.environ["PATH"] = path_without_nde(os.environ["PATH"], place)

# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The page about accounts, with a pretended AccountsService: nobody of this computer is touched."""

import os
import sys
from pathlib import Path

import pytest

sys.path.insert(0, os.environ["NDE_TESTS"])
sys.path.insert(0, str(Path(__file__).parent))  # first, as both have a test_settings

from conftest import png, wait_for  # noqa: E402
from system_services import AccountsService, account  # noqa: E402
from test_settings import LEFT, TOP, called, click, corner, desk, open_page, programs, rest, service  # noqa: E402, F401

KEYS = TOP + 136            # below the own picture and name
SECOND = LEFT + 232 + 40    # the key beside the first one
PEOPLE = KEYS + 48 + 60 + 26
ROW = 66
ZOFIA = 4001


@pytest.fixture
def people(desk):  # noqa: F811
    s = service(desk, AccountsService, users=[
        account(os.getuid(), "me", "Test Person", True), account(ZOFIA, "zofia", "Zofia Nowak"),
        account(4002, "adam", "Adam Nowak", True), account(99, "robot", "Robot", SystemAccount=("b", True))])
    open_page(desk, "accounts")
    return s


def dialog(d):
    wait_for(lambda: d.active() not in (None, 0, d.window.id), "the window with questions")
    rest(d)


def back(d):
    wait_for(lambda: d.active() == d.window.id, "it is answered")
    rest(d)


FACE, FACES, COLUMNS = 84 + 12, 15, 6  # with the gap; how many; in a row
FACE_ROWS = -(-FACES // COLUMNS)


def face_from_a_file(d, file):
    """Past the pictures that are there to choose from."""
    click(d, LEFT + 40, KEYS + 18)
    rest(d)
    click(d, LEFT + 40, KEYS + 48 + FACE_ROWS * FACE + 18)
    dialog(d)
    d.type(str(file))
    d.type_key("Return")


def test_change_the_own_name(desk, people):  # noqa: F811
    click(desk, LEFT + 40, KEYS + 48 + 18)
    dialog(desk)
    desk.keys("Control_L", "a")
    desk.type("New Name")
    desk.type_key("Return")
    wait_for(lambda: people.called("SetRealName"), "the service is asked")
    assert people.called("SetRealName") == [(people.path(os.getuid()), ("New Name",))]
    back(desk)


def test_choose_a_picture(desk, people):  # noqa: F811
    file = desk.tmp_path / "wide.png"
    png(file, [["c81e3c"] * 90] * 60)
    left, top = LEFT + 6 + 20, TOP + 6 + 20
    face_from_a_file(desk, file)
    face = desk.tmp_path / ".face"
    wait_for(face.exists, "the picture")
    data = face.read_bytes()
    assert data.startswith(b"\x89PNG") and data[16:24] == (60).to_bytes(4, "big") * 2, "a square of its middle"
    wait_for(lambda: people.called("SetIconFile"), "the service gets it too")
    assert people.called("SetIconFile")[0][1] == (str(face),)
    back(desk)
    x, y = corner(desk)
    wait_for(lambda: desk.pixels(x + left, y + top, 1, 1)== {"c81e3c"}, "it is shown")
    # And away with it again.
    click(desk, SECOND, KEYS + 18)
    dialog(desk)
    desk.type_key("Return")
    wait_for(lambda: not face.exists(), "it is gone")
    wait_for(lambda: people.called("SetIconFile")[-1][1] == ("",), "there too")


def test_choose_one_of_the_faces(desk, people):  # noqa: F811
    click(desk, LEFT + 40, KEYS + 18)
    rest(desk)
    x, y = corner(desk)
    row = desk.pixels(x + LEFT, y + KEYS + 48, COLUMNS * FACE, FACE)
    assert len(row) > 100, "pictures"
    click(desk, LEFT + FACE + 42, KEYS + 48 + 42)  # the penguin
    face = desk.tmp_path / ".face"
    wait_for(face.exists, "the picture")
    assert face.read_bytes()[16:24] == (384).to_bytes(4, "big") * 2
    wait_for(lambda: people.called("SetIconFile"), "the service gets it too")
    rest(desk)
    wait_for(lambda: len(desk.pixels(x + LEFT + 6, y + TOP + 6, 112, 112)) > 1000, "it is shown")
    assert len(desk.pixels(x + LEFT, y + KEYS + 48, COLUMNS * FACE, FACE)) < len(row) / 10, "the others are gone"


def test_former_pictures(desk, people):  # noqa: F811
    """One that was there before can be had again, and removed for good."""
    face, kept = desk.tmp_path / ".face", Path(desk.env.get("XDG_DATA_HOME", desk.tmp_path / ".local/share")) / "nexo/portraits"
    png(face, [["0000ff"] * 40] * 40)
    first = face.read_bytes()
    click(desk, LEFT + 40, KEYS + 18)
    rest(desk)
    click(desk, LEFT + FACE + 42, KEYS + 48 + 42)  # the penguin
    wait_for(lambda: face.read_bytes() != first, "another picture")
    assert [f.read_bytes() for f in kept.iterdir()] == [first], "the old one is kept"
    rest(desk)
    click(desk, LEFT + 40, KEYS + 18)
    rest(desk)
    former = KEYS + 48 + FACE_ROWS * FACE + 26
    x, y = corner(desk)
    assert "0000ff" in desk.pixels(x + LEFT, y + former, FACE, FACE), "it is shown"
    click(desk, LEFT + 30, former + 42)
    wait_for(lambda: len(list(kept.iterdir())) == 2, "the fox is a former one now")
    wait_for(lambda: desk.pixels(x + LEFT + 40, y + TOP + 60, 1, 1) == {"0000ff"}, "the blue one is back")
    rest(desk)
    click(desk, LEFT + 40, KEYS + 18)
    rest(desk)
    click(desk, LEFT + 84 - 8, former + 8)  # the cross of the newest
    dialog(desk)
    desk.type_key("Return")
    wait_for(lambda: len(list(kept.iterdir())) == 1, "removed")
    assert face.exists()


def test_no_picture_at_all(desk, people):  # noqa: F811
    file = desk.tmp_path / "broken.png"
    file.write_bytes(b"\x89PNG\r\n\x1a\nnothing")
    png(desk.tmp_path / ".face", [["0000ff"] * 10] * 10)
    before = (desk.tmp_path / ".face").read_bytes()
    face_from_a_file(desk, file)
    back(desk)
    assert (desk.tmp_path / ".face").read_bytes() == before, "the old one stays"
    assert not people.called("SetIconFile")


@pytest.fixture
def passwd(desk):  # noqa: F811
    """Before the settings start, which look for it on their path."""
    programs(desk, passwd=f'cat > "{desk.tmp_path}/typed"\n[ ! -e "{desk.tmp_path}/no" ] || {{ echo "New password: Too short" >&2; exit 1; }}')


def test_change_the_own_password(desk, passwd, people):  # noqa: F811
    click(desk, SECOND, KEYS + 48 + 18)
    dialog(desk)
    for word in ("old one", "new one", "new one"):
        desk.type(word)
        desk.type_key("Tab")
    desk.type_key("Return")
    typed = desk.tmp_path / "typed"
    wait_for(lambda: typed.exists() and typed.read_text(encoding="utf-8").count("\n") == 3, "passwd gets them")
    assert typed.read_text(encoding="utf-8") == "old one\nnew one\nnew one\n"
    assert called(desk) == ["passwd "], "nothing on the command line, which everybody can see"


def test_a_new_password_typed_wrong(desk, people):  # noqa: F811
    click(desk, LEFT + 40, PEOPLE + ROW + 30)  # Zofia, after Adam
    rest(desk)
    click(desk, LEFT + 40, PEOPLE + 2 * ROW + 48 + 18)
    dialog(desk)
    desk.type("one")
    desk.type_key("Tab")
    desk.type("two")
    desk.type_key("Return")
    rest(desk)
    assert desk.active() != desk.window.id and not people.called("SetPassword"), "it asks again"
    desk.keys("Control_L", "a")
    desk.type("one")
    desk.type_key("Return")
    path, (password, hint) = wait_for(lambda: people.called("SetPassword"), "the password")[0]
    assert path == people.path(ZOFIA) and hint == ""
    assert password.startswith("$") and "one" not in password, "only a hash"


def test_make_an_administrator(desk, people):  # noqa: F811
    click(desk, LEFT + 40, PEOPLE + ROW + 30)
    rest(desk)
    click(desk, LEFT + 20, PEOPLE + 2 * ROW + 18)
    wait_for(lambda: people.called("SetAccountType") == [(people.path(ZOFIA), (1,))], "an administrator")


@pytest.mark.parametrize("key, left", [("Escape", True), ("Return", False)])
def test_remove(desk, people, key, left):  # noqa: F811
    click(desk, LEFT + 40, PEOPLE + ROW + 30)
    rest(desk)
    click(desk, SECOND, PEOPLE + 2 * ROW + 48 + 18)
    dialog(desk)
    desk.type_key(key)
    back(desk)
    assert people.called("DeleteUser") == ([] if left else [(people.PATH, (ZOFIA, False))]), "never the files without being told"


def test_add_somebody(desk, people):  # noqa: F811
    click(desk, LEFT + 40, PEOPLE + 2 * ROW + 18)
    dialog(desk)
    desk.type("Ewa Lis")
    for word in ("", "secret", "secret"):
        desk.type_key("Tab")
        desk.type(word)
    desk.type_key("Return")
    assert wait_for(lambda: people.called("CreateUser"), "a new account")[0][1] == ("ewa", "Ewa Lis", 0)
    path, (password, _) = wait_for(lambda: people.called("SetPassword"), "its password")[0]
    assert path == people.path(4004) and password.startswith("$")
    back(desk)


def test_an_existing_name(desk, people):  # noqa: F811
    click(desk, LEFT + 40, PEOPLE + 2 * ROW + 18)
    dialog(desk)
    desk.type("Root")  # every system has this one
    for word in ("", "secret", "secret"):
        desk.type_key("Tab")
        desk.type(word)
    desk.type_key("Return")
    rest(desk)
    assert desk.active() != desk.window.id and not people.called("CreateUser"), "it says so and asks again"


def test_without_the_service(desk, passwd):  # noqa: F811
    """What is about the user alone still works."""
    open_page(desk, "accounts")
    file = desk.tmp_path / "blue.png"
    png(file, [["0000ff"] * 10] * 10)
    face_from_a_file(desk, file)
    wait_for((desk.tmp_path / ".face").exists, "the picture")
    back(desk)
    click(desk, LEFT + 40, KEYS + 48 + 18)  # nobody could change the name
    dialog(desk)
    for word in ("a", "b", "b"):
        desk.type(word)
        desk.type_key("Tab")
    desk.type_key("Return")
    wait_for(lambda: called(desk) == ["passwd "], "the password too")

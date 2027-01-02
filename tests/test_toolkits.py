# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""The look of the desktop for programs with GTK and Qt, and how it goes again."""

import re
import struct
from pathlib import Path

import pytest
from conftest import SCREEN, Desktop, wait_for
from Xlib import X, Xatom
from Xlib.protocol import rq

# Said besides our own theme.
OURS = {"Gtk/DecorationLayout": "icon:minimize,maximize,close", "Gtk/DialogsUseHeader": 0,
        "Gtk/MenuImages": 1, "Gtk/ButtonImages": 1}
KDE = "[General]\nColorScheme=Mine\nfixed=Mono,10\n\n[Colors:View]\nBackgroundNormal=1,2,3\n"


@pytest.fixture
def desk(tmp_path):
    (tmp_path / "kdeglobals").write_text(KDE, encoding="utf-8")
    d = Desktop(tmp_path)
    d.daemon = d.start_settings()
    yield d
    d.close()


def xsettings(d):
    """What GTK programs read, as the specification describes it."""
    owner = d.dpy.get_selection_owner(d.dpy.intern_atom("_XSETTINGS_S0"))
    if owner == X.NONE:
        return None
    atom = d.dpy.intern_atom("_XSETTINGS_SETTINGS")
    data = bytes(owner.get_full_property(atom, X.AnyPropertyType).value)
    order = "<" if data[0] == 0 else ">"
    count, at, out = struct.unpack_from(order + "I", data, 8)[0], 12, {}
    for _ in range(count):
        kind, length = struct.unpack_from(order + "BxH", data, at)
        name = data[at + 4:at + 4 + length].decode()
        at += 4 + (length + 3) // 4 * 4 + 4
        if kind == 0:
            out[name] = struct.unpack_from(order + "i", data, at)[0]
            at += 4
            continue
        assert kind == 1, "a text"
        length = struct.unpack_from(order + "I", data, at)[0]
        out[name] = data[at + 4:at + 4 + length].decode()
        at += 4 + (length + 3) // 4 * 4
    assert at == len(data)
    return out


def read(path):
    return path.read_text(encoding="utf-8")


def test_follow_the_look(desk):
    wait_for(lambda: xsettings(desk) == OURS | {"Net/ThemeName": "NDE-light-blue-round"}, "the theme for GTK")
    themes = desk.tmp_path / ".themes"
    for file in ("gtk-2.0/gtkrc", "gtk-3.0/gtk.css", "gtk-4.0/gtk.css", "index.theme"):
        assert (themes / "NDE-light-blue-round" / file).is_file()
    wait_for(lambda: "ColorScheme=NDE-light-blue\n" in read(desk.tmp_path / "kdeglobals"), "KDE's programs")
    desk.setting("Theme", ("s", "dark"))
    wait_for(lambda: xsettings(desk) == OURS | {"Net/ThemeName": "NDE-dark-blue-round-dark"}, "the dark one")
    assert [t.name for t in themes.iterdir()] == ["NDE-dark-blue-round-dark"], "only the one in use"
    css = read(themes / "NDE-dark-blue-round-dark/gtk-3.0/gtk.css")
    rc = read(themes / "NDE-dark-blue-round-dark/gtk-2.0/gtkrc")
    pictures = set(re.findall(r'file = "([^"]+)"', rc))
    assert len(pictures) > 20
    for picture in pictures:
        start = (themes / "NDE-dark-blue-round-dark/gtk-2.0" / picture).read_bytes()[:8]
        assert start == b"\x89PNG\r\n\x1a\n", picture
    assert "gtk-contained-dark.css" in css and "KEYpx" not in css
    assert re.search(r"decoration\S*, decoration:backdrop\S* \{ transition: none; \}", css), "windows would change their size"
    for version in "56":
        conf = read(desk.tmp_path / f"qt{version}ct/qt{version}ct.conf")
        palette = desk.tmp_path / "nexo/qt-NDE-dark-blue.conf"
        assert f"color_scheme_path={palette}\n" in conf and palette.is_file()
    kde = read(desk.tmp_path / "kdeglobals")
    assert "BackgroundNormal=1,2,3" not in kde and "fixed=Mono,10\n" in kde


def test_choices(desk):
    desk.setting("GtkTheme", ("s", "Their Theme"))
    desk.setting("IconTheme", ("s", "Icons"))
    wait_for(lambda: xsettings(desk) == {"Net/ThemeName": "Their Theme", "Net/IconThemeName": "Icons"}, "others")
    assert not (desk.tmp_path / "gtk-4.0/gtk.css").exists(), "no colours over another theme"
    assert "[Icons]\nTheme=Icons\n" in read(desk.tmp_path / "kdeglobals")
    desk.setting("GtkTheme", ("s", "-"))
    desk.setting("IconTheme", ("s", ""))
    desk.setting("QtColours", ("b", False))
    wait_for(lambda: xsettings(desk) == {}, "all as the user has it")
    wait_for(lambda: read(desk.tmp_path / "kdeglobals") == KDE, "KDE's too")
    assert not (desk.tmp_path / "qt6ct/qt6ct.conf").exists()


def test_kde_programs_with_their_own_colours(tmp_path):
    """Theirs would win; they come back, and a file without any isn't touched."""
    own, other = "[UiSettings]\nColorScheme=Theirs\n\n[View]\nWide=1\n", "[View]\nWide=1\n"
    (tmp_path / "dolphinrc").write_text(own, encoding="utf-8")
    (tmp_path / "okularrc").write_text(other, encoding="utf-8")
    (tmp_path / "store").write_text(own, encoding="utf-8")
    (tmp_path / "katerc").symlink_to(tmp_path / "store")
    schemes = tmp_path / ".local/share/color-schemes"
    schemes.mkdir(parents=True)
    (schemes / "Theirs.colors").write_text("theirs", encoding="utf-8")
    d = Desktop(tmp_path)
    try:
        d.daemon = d.start_settings()
        for theme in ("light", "dark"):
            d.setting("Theme", ("s", theme))
            named = f"[UiSettings]\nColorScheme=NDE-{theme}-blue\n"
            wait_for(lambda n=named: n in read(tmp_path / "dolphinrc"), "ours in the program's file")
            wait_for(lambda n=named: n in read(tmp_path / "kdeglobals"), "ours for the others")
            files = {f.name for f in schemes.iterdir()}
            assert files == {"Theirs.colors", f"NDE-{theme}-blue.colors"}, "only the one in use"
            scheme = read(schemes / f"NDE-{theme}-blue.colors")
            assert f"Name=NDE-{theme}-blue\n" in scheme and "[Colors:Window]\n" in scheme
        assert read(tmp_path / "okularrc") == other
        assert (tmp_path / "katerc").is_symlink() and read(tmp_path / "store") == own
        d.daemon.terminate()
        d.daemon.wait(5)
        assert read(tmp_path / "dolphinrc") == own
        assert [f.name for f in schemes.iterdir()] == ["Theirs.colors"]
    finally:
        d.close()


def resources(d):
    d.dpy.sync()
    value = d.root.get_full_property(Xatom.RESOURCE_MANAGER, X.AnyPropertyType)
    return value.value.decode() if value else ""


def test_cursors(desk):
    before = "Xft.dpi:\t96\nXcursor.size:\t20\n"
    desk.root.change_property(Xatom.RESOURCE_MANAGER, Xatom.STRING, 8, before.encode())
    desk.dpy.sync()
    desk.setting("GtkTheme", ("s", "-"))
    desk.setting("CursorTheme", ("s", "Mine"))
    desk.setting("CursorSize", ("u", 48))
    wait_for(lambda: xsettings(desk) == {"Gtk/CursorThemeName": "Mine", "Gtk/CursorThemeSize": 48}, "GTK's")
    wait_for(lambda: sorted(resources(desk).splitlines()) == ["Xcursor.size:\t48", "Xcursor.theme:\tMine", "Xft.dpi:\t96"],
             "for all others")
    kde = desk.tmp_path / "kcminputrc"
    assert read(kde) == "[Mouse]\ncursorTheme=Mine\ncursorSize=48\n"
    desk.setting("CursorTheme", ("s", ""))
    wait_for(lambda: "Mine" not in resources(desk) and "Xcursor.size:\t48" in resources(desk), "only the size")
    desk.daemon.terminate()
    assert desk.daemon.wait(5) == 0
    assert sorted(resources(desk).splitlines()) == sorted(before.splitlines())


def test_all_is_back_at_the_end(desk):
    assert (desk.tmp_path / "gtk-4.0/gtk.css").exists(), "the colours for libadwaita"
    desk.daemon.terminate()
    assert desk.daemon.wait(5) == 0
    assert read(desk.tmp_path / "kdeglobals") == KDE
    assert not (desk.tmp_path / "qt5ct/qt5ct.conf").exists()
    assert not (desk.tmp_path / "gtk-4.0/gtk.css").exists()
    assert xsettings(desk) is None


def test_all_is_back_after_a_crash(desk):
    desk.daemon.kill()
    desk.daemon.wait(5)
    assert read(desk.tmp_path / "kdeglobals") != KDE
    desk.daemon = desk.start_settings()
    desk.daemon.terminate()
    assert desk.daemon.wait(5) == 0
    assert read(desk.tmp_path / "kdeglobals") == KDE


def test_all_is_back_when_the_server_goes(desk):
    next(p for p in desk.processes if "-displayfd" in p.args).kill()
    desk.daemon.wait(5)
    assert read(desk.tmp_path / "kdeglobals") == KDE


def test_the_users_own_colours_stay(tmp_path):
    own = tmp_path / "gtk-4.0/gtk.css"
    own.parent.mkdir()
    own.write_text("/* mine */", encoding="utf-8")
    d = Desktop(tmp_path)
    try:
        daemon = d.start_settings()
        wait_for(lambda: "NDE begin" in read(own), "ours after theirs")
        assert read(own).startswith("/* mine */\n") and "@define-color accent_bg_color" in read(own)
        assert not (tmp_path / "gtk-3.0/gtk.css").exists(), "the theme is enough"
        d.setting("Theme", ("s", "dark"))
        wait_for(lambda: xsettings(d) == OURS | {"Net/ThemeName": "NDE-dark-blue-round-dark"}, "the dark one")
        assert read(own).count("NDE begin") == 1
        daemon.kill()  # and the next one tidies up after it
        daemon.wait(5)
        daemon = d.start_settings()
        daemon.terminate()
        daemon.wait(5)
        assert read(own) == "/* mine */"
        # What is only a link to somewhere stays as it is.
        store = tmp_path / "store.css"
        own.rename(store)
        own.symlink_to(store)
        daemon = d.start_settings()
        wait_for(lambda: xsettings(d), "it is in effect")
        assert own.is_symlink() and read(store) == "/* mine */"
    finally:
        d.close()


def test_another_manager_stays(tmp_path):
    d = Desktop(tmp_path)
    try:
        window = d.root.create_window(-1, -1, 1, 1, 0, X.CopyFromParent)
        atom = d.dpy.intern_atom("_XSETTINGS_S0")
        window.set_selection_owner(atom, X.CurrentTime)
        d.dpy.sync()
        d.start_settings()
        d.setting("Theme", ("s", "dark"))
        assert d.dpy.get_selection_owner(atom) == window
    finally:
        d.close()


def test_styles(desk):
    """A theme of NTK's as the desktop's style: also for GTK and the title bars, and one that is gone does no harm."""
    look = desk.dpy.intern_atom("_NEXO_THEME")

    def words():
        found = desk.root.get_full_property(look, X.AnyPropertyType)
        return found.value.decode().split() if found else []
    wait_for(lambda: words() == ["light", "blue", "round"], "our own style")
    desk.setting("Style", ("s", "retro"))
    wait_for(lambda: "plane=AEB2C3" in words(), "the blue-grey of its windows")
    assert {"window-radius=0", "key-radius=0", "key-drawing=bevel"} <= set(words())
    assert any(word.startswith("font=Helvetica,Nimbus+Sans,Liberation+Sans,") for word in words())
    wait_for(lambda: xsettings(desk)["Net/ThemeName"] == "NDE-light-blue-retro", "the theme for GTK")
    theme = desk.tmp_path / ".themes/NDE-light-blue-retro"
    for css in (read(theme / "gtk-3.0/gtk.css"), read(theme / "gtk-4.0/gtk.css")):
        assert "@define-color window_bg_color #aeb2c3;" in css and "@nde_light @nde_dark" in css
        assert not re.search("(KEY|FIELD|EDGE|POPUP|CHECK|PLANE|SMALL)px", css)
    assert 'bg[NORMAL] = "#aeb2c3"' in read(theme / "gtk-2.0/gtkrc")
    assert "BackgroundNormal=174,178,195\n" in read(desk.tmp_path / "kdeglobals"), "and for KDE"
    desk.setting("Style", ("s", "material"))
    wait_for(lambda: xsettings(desk)["Net/ThemeName"] == "NDE-light-blue-material", "Material for GTK")
    css = read(desk.tmp_path / ".themes/NDE-light-blue-material/gtk-3.0/gtk.css")
    assert "solid @nde_key_edge; border-radius: 99px" in css, "its keys are as round as can be"
    assert "solid @nde_field_edge; border-radius: 4px" in css and "@nde_light @nde_dark" not in css
    wait_for(lambda: "key-radius=12" in words(), "and in the title bars")
    desk.setting("StyleCorners", ("s", "square"))  # the user's choice counts in every style
    wait_for(lambda: {"key-radius=3", "window-radius=4"} <= set(words()), "square corners")
    wait_for(lambda: xsettings(desk)["Net/ThemeName"] == "NDE-light-blue-material-square", "for GTK as well")
    desk.setting("StyleCorners", ("s", ""))
    wait_for(lambda: "key-radius=12" in words(), "its own again")
    desk.setting("Style", ("s", "no-such-style"))
    wait_for(lambda: "plane=FFFFFF" in words(), "our own again")
    desk.setting("Style", ("s", "reliefui"))
    wait_for(lambda: words() == ["light", "blue", "round"], "nothing to add")
    assert desk.daemon.poll() is None


def test_own_fonts_and_clear_text(desk):
    """They go over those of every style, and away again without a trace."""
    look = desk.dpy.intern_atom("_NEXO_THEME")

    def words():
        found = desk.root.get_full_property(look, X.AnyPropertyType)
        return found.value.decode().split() if found else []
    kde = desk.tmp_path / "kdeglobals"
    desk.setting("Font", ("s", "Some Font"))
    wait_for(lambda: "font=Some+Font" in words(), "in the title bars")
    wait_for(lambda: xsettings(desk).get("Gtk/FontName") == "Some Font 10", "for GTK")
    wait_for(lambda: "font=Some Font,10," in read(kde), "for KDE")
    desk.setting("Style", ("s", "retro"))
    wait_for(lambda: any(word.startswith("font=Some+Font,Helvetica,") for word in words()), "before that of the style")
    desk.setting("Font", ("s", ""))
    wait_for(lambda: any(word.startswith("font=Helvetica,") for word in words()), "the style's own again")
    wait_for(lambda: "Gtk/FontName" not in xsettings(desk), "GTK's own")
    desk.setting("Theme", ("s", "dark"))
    own = wait_for(lambda: next((w for w in words() if w.startswith("text=") and words()[0] == "dark"), None), "its letters")
    for theme, letters in (("dark", "text=FFFFFF"), ("light", "text=000000")):
        desk.setting("Theme", ("s", theme))
        desk.setting("ClearText", ("b", True))
        wait_for(lambda: words()[0] == theme and letters in words(), letters)  # noqa: B023 - used at once
    desk.setting("Theme", ("s", "dark"))
    desk.setting("ClearText", ("b", False))
    wait_for(lambda: words()[0] == "dark" and own in words(), "those of the style")
    desk.setting("Theme", ("s", "light"))
    desk.setting("Style", ("s", "reliefui"))
    wait_for(lambda: words() == ["light", "blue", "round"], "nothing to add")


def test_a_palette(desk):
    """Colours that the user has made, for GTK, Qt and KDE too, with the corners that were chosen."""
    themes = Path(desk.env["XDG_DATA_HOME"]) / "ntk/themes"
    themes.mkdir(parents=True, exist_ok=True)
    (themes / "colours-mine-1.theme.json").write_text(
        '{"name": "Mine", "palette": {"window": "#203040", "ink": "#ddeeff"}, "colors": {"ground": "window", "text": "ink"}}', encoding="utf-8")
    desk.setting("Theme", ("s", "dark"))
    desk.setting("Corners", ("s", "square"))
    desk.setting("Style", ("s", "colours-mine-1"))
    wait_for(lambda: xsettings(desk)["Net/ThemeName"] == "NDE-dark-blue-colours-mine-1-square-dark", "the theme for GTK")
    theme = desk.tmp_path / ".themes/NDE-dark-blue-colours-mine-1-square-dark"
    assert "@define-color window_bg_color #203040;" in read(theme / "gtk-3.0/gtk.css")
    assert 'bg[NORMAL] = "#203040"' in read(theme / "gtk-2.0/gtkrc")
    assert "BackgroundNormal=32,48,64\n" in read(desk.tmp_path / "kdeglobals")
    palette = next((desk.tmp_path / "nexo").glob("qt-NDE-*.conf"))
    assert "203040" in read(palette).lower(), "Qt's"


def cursor_file(colour):
    """One picture of 24 by 24 pixels, as Xcursor has it."""
    head = b"Xcur" + struct.pack("<III", 16, 0x10000, 1) + struct.pack("<III", 0xFFFD0002, 24, 28)
    return head + struct.pack("<IIIIIIIII", 36, 0xFFFD0002, 24, 1, 24, 24, 0, 0, 0) + struct.pack("<I", colour) * 24 * 24


class SetCursorName(rq.Request):
    """Of XFixes; python-xlib doesn't have it."""
    _request = rq.Struct(rq.Card8("opcode"), rq.Opcode(23), rq.RequestLength(), rq.Card32("cursor"),
                         rq.LengthOf("name", 2), rq.Pad(2), rq.String8("name"))


def test_cursors_of_running_programs(tmp_path):
    """The pointer over a window that is there already changes too."""
    (tmp_path / "Blue/cursors").mkdir(parents=True)
    (tmp_path / "Blue/cursors/left_ptr").write_bytes(cursor_file(0xFF0000FF))
    d = Desktop(tmp_path, env={"XCURSOR_PATH": str(tmp_path)})
    try:
        d.start_settings()
        d.dpy.xfixes_query_version()
        # As a program that has loaded it from the theme before.
        dot = d.root.create_pixmap(8, 8, 1)
        dot.fill_rectangle(dot.create_gc(foreground=1), 0, 0, 8, 8)
        red = dot.create_cursor(dot, (65535, 0, 0), (0, 0, 0), 0, 0)
        SetCursorName(display=d.dpy.display, opcode=d.dpy.display.get_extension_major("XFIXES"), cursor=red.id, name="left_ptr")
        window = d.root.create_window(0, 0, *SCREEN, 0, X.CopyFromParent, override_redirect=1, cursor=red)
        window.map()

        def shown():
            image = d.dpy.xfixes_get_cursor_image(d.root)
            return {pixel & 0xFFFFFF for pixel in image.cursor_image if pixel >> 24}
        wait_for(lambda: shown() == {0xFF0000}, "red")
        d.setting("CursorTheme", ("s", "Blue"))
        wait_for(lambda: shown() == {0x0000FF}, "blue")
    finally:
        d.close()

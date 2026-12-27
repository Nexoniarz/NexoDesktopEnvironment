# Nexo Desktop Environment

The desktop programs of NDE. Made by Nexoniarz.

NDE is a desktop for X11, made for [XPrism](https://github.com/XPrismOrg/xserver) and
[XLibre](https://github.com/X11Libre/xserver). Its layout follows Windows 8.1, its look is
[ReliefUI](https://github.com/Nexoniarz/ReliefUI), and its programs use
[NTK](https://github.com/Nexoniarz/novatoolkit). The window manager, NexoWM, has a
repository of its own.

## nexo-notify

Shows the notifications of all programs (`org.freedesktop.Notifications`): white popups in
the top right corner.

- A click goes to the program, on whatever workspace its window is.
- When there is something to choose, a click slides the popup open and shows the choices.
- The cross or a right click takes it away; under the pointer it doesn't time out.
- Critical ones have a red light and stay until they are closed.
- Up to four show at a time; the others wait for their turn.

## nexo-taskbar

The bar at the bottom of the screen.

- Start has the installed programs by category, until the start screen is there.
- Pinned programs come first, then the others that run. What runs is a key that stands up,
  the one in use is pressed and has a long light. Windows of one program share a button.
- A click starts, shows or minimizes; the middle key starts another one; the right one opens
  a menu to pin, unpin and close.
- The narrow key at the right edge shows the desktop.
- Icons come from the icon theme set in your system. The pinned programs are in
  `~/.config/nexo/taskbar.conf`.

## Build

NTK is taken from an installation, or from `../../novatoolkit/build`; build it first.

```sh
nix develop path:.
cmake --preset default
cmake --build --preset default
ctest --preset default
```

The tests need NexoWM, built in `../NexoWindowManager-X11` (or `-DNEXOWM=/path/to/nexowm`).
They run on an X server and a bus of their own. The `sanitize` preset uses ASan and UBSan.

To try one in the session you use, until you press Ctrl+C:

```sh
build/default/taskbar/nexo-taskbar
build/default/notifications/nexo-notify --replace
notify-send "Hello" "It works" --action=yes=Yes --action=no=No
```

## Translations

Add the language to `po/LINGUAS` and translate `po/nde.pot` as `po/<language>.po`. After
changing texts: `cmake --build --preset default --target update-translations`.

## License

[Apache-2.0](LICENSE). NTK is under the LGPL 2 with exceptions that allow static linking.

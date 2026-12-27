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

- Start, or the Super key alone, opens the start screen. A right click on it has the desktop,
  sleep, restart, shut down and the programs in menus.
- Pinned programs come first, then the others that run. What runs is a key that stands up,
  the one in use is pressed and has a long light. Windows of one program share a button.
- A click starts, shows or minimizes; the middle key starts another one; the right one opens
  a menu with the program's own actions, and to pin, unpin and close. Pinned ones are dragged
  into another order.
- A right click on an empty place arranges the windows (cascade, stacked, side by side) and
  makes the buttons small. A click on the clock opens a calendar.
- The tray takes both kinds of icons: StatusNotifierItem with its menus, and the older ones that
  are windows (XEMBED). Icons that ask not to be seen wait behind the arrow.
- The narrow key at the right edge shows the desktop.
- Icons come from the icon theme set in your system. The pinned programs are in
  `~/.config/nexo/taskbar.conf`.

The start screen covers the whole screen:

- Tiles in four sizes, coloured like their icons or as you choose with a right click.
- Typing searches at once, Enter starts the first one found. Below are all programs by category.
- The button with the circles has patterns and colours for the background.
- It closes on Escape, Super, a click beside the tiles, or when another window comes up. All of
  it is in `~/.config/nexo/start.conf`.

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

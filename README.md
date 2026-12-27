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

To try it in the session you use, until you press Ctrl+C:

```sh
build/default/notifications/nexo-notify --replace
notify-send "Hello" "It works" --action=yes=Yes --action=no=No
```

## Translations

Add the language to `po/LINGUAS` and translate `po/nde.pot` as `po/<language>.po`. After
changing texts: `cmake --build --preset default --target update-translations`.

## License

[Apache-2.0](LICENSE). NTK is under the LGPL 2 with exceptions that allow static linking.

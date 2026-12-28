# NexoWM

**The X11 window manager of the Nexo Desktop Environment (NDE).** Made by Nexoniarz.

Native X11, and it stays that way. It looks like [ReliefUI](https://github.com/Nexoniarz/ReliefUI)
and is written in C++20 on xcb, Cairo and Pango, without a GUI toolkit.

## X servers

| Server | |
|---|---|
| [XPrism](https://github.com/XPrismOrg/xserver) | recommended |
| [XLibre](https://github.com/X11Libre/xserver) | recommended |
| X.Org Server | works; a notice suggests moving to one of the above |

On a server with namespaces (XPrism), windows of confined programs carry the
name of their namespace in the title bar, so you always see what runs in a sandbox.

## What it does

- Moving, resizing, sticking to edges, tiling to halves and quarters, maximizing, fullscreen
- Workspaces, several monitors (RandR 1.5), panels that reserve space
- The program's icon in the title bar and the list; a light where it has none
- Alt+Tab with a list, dialogs that stay with their windows
- Programs can't take the focus while you work; they ask for attention instead
- ICCCM and EWMH, so panels, pagers and Qt, GTK and other programs work with it
- Scales with `Xft.dpi`; themes, accents and keys from one file, reloaded with SIGHUP
- `--replace` takes over from a running window manager, and leaving gives all windows back

## nexo-compositor

A program of its own, started next to the window manager: shadows, smooth round corners,
see-through windows and drawing without tearing, with RENDER and Present. A window that fills
a monitor goes to the screen directly. Panels say how they want to look with `_NEXO_LOOK`, two
CARDINALs: the radius of the corners, and how high they stand (0 to 3); NexoWM adds the colour and
the width of the line around a window. Without a compositor NexoWM cuts the corners itself.

## Build

```sh
nix develop path:.                  # or install what CMakeLists.txt asks for
cmake --preset default
cmake --build --preset default
ctest --preset default -j3
```

The `sanitize` preset builds with AddressSanitizer and UBSan. The tests start
their own X servers without a screen and don't touch yours.
`NEXOWM_TEST_XSERVER=/path/to/Xvfb` tests against another server.

To try it in a window, with an X server that has Xephyr:

```sh
Xephyr :5 -screen 1280x800 &
DISPLAY=:5 build/default/nexowm
```

## Keys

| | |
|---|---|
| Alt+Tab, Alt+Shift+Tab | switch windows |
| Alt+F4 | close |
| Super+Up / Super+Down | maximize / minimize |
| Super+Left / Super+Right | tile to a half |
| Super+Shift+Up / Down | from a half to a quarter |
| Super+F | fullscreen |
| Super+D | show the desktop |
| Super+L | lock the screen (`nexo-lock`) |
| Print, Alt+Print, Shift+Print | a picture of the screen, the window, or a part (`nexo-screenshot`) |
| Super+1 … 4, Ctrl+Alt+Left/Right | go to a workspace |
| Super+Shift+1 … 4 | take the window to a workspace |
| Super+Return | terminal |
| Super+drag, Super+right drag | move, resize from anywhere |

All of them can be changed in `~/.config/nexo/nexowm.conf`; see
[the example](data/nexowm.conf.example). `nexowm --check-config` finds mistakes.

## Translations

Add the language to `po/LINGUAS`, copy `po/nexowm.pot` to `po/<language>.po` and
translate it. After changing texts in the code, run
`cmake --build --preset default --target update-translations`.

## Not there yet

- Title bar menu, moving windows with the keyboard
- `_NET_WM_SYNC_REQUEST` (smoother resizing) and `_NET_WM_PING` (programs that hang)

## License

[Apache-2.0](LICENSE). `third_party/reliefui` is ReliefUI's token header, also Apache-2.0.

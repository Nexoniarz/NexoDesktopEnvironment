# NexoTerminal

The terminal of the Nexo Desktop Environment. Made by Nexoniarz.

- The letters are drawn by the graphics card: one OpenGL 3.3 call for the whole window. Without
  OpenGL 3.3 it draws in software by itself.
- A thread for each program reads and interprets its output, so the window stays usable while
  something prints without end.
- Tabs, search, links, a history of up to a million lines, 16 million colours, all kinds of
  underlines, wide and combined characters, colour emoji, lines and boxes that join exactly.
- Follows the theme of the desktop, also while it runs.

It needs X11. There is no Wayland version.

## Keys

| Keys                                        | What they do                                 |
|---------------------------------------------|----------------------------------------------|
| Ctrl+Shift+C, Ctrl+Shift+V                  | Copy, paste                                  |
| Shift+Insert, middle button                 | Paste what is marked                         |
| Ctrl+Shift+A, Ctrl+Shift+F                  | Select all, search                           |
| Ctrl+Shift+T, Ctrl+Shift+N                  | New tab, new window                          |
| Ctrl+Shift+W, Ctrl+Shift+Q                  | Close the tab, the window                    |
| Ctrl+Tab, Ctrl+Page Down; Alt+1 ... Alt+9   | Next tab; a tab by its number                |
| Ctrl+Shift+Tab, Ctrl+Page Up                | Previous tab                                 |
| Shift+Page Up, Page Down, Home, End         | Move through the history                     |
| Ctrl+plus, Ctrl+minus, Ctrl+0               | Larger, smaller, usual letters               |
| F11                                         | Full screen                                  |
| Ctrl+click                                  | Open a link                                  |
| Shift with the mouse                        | Mark text when a program uses the mouse      |

## Options

`nexo-terminal [--working-directory=PLACE] [--title=TEXT] [-e COMMAND [ARGUMENT]...]`

`NEXO_TERMINAL_RENDERER=software` turns OpenGL off.

The preferences are in `~/.config/nexo/terminal.conf`:

```
font = JetBrains Mono
font-size = 11
colours = night
history = 10000
cursor = block
cursor-blinks = yes
```

`colours`: `auto` (like the desktop), `dark`, `light`, `black`, `night`, `paper`; `cursor`: `block`, `underline`, `bar`.

## How fast, and how complete

[vtebench](https://github.com/alacritty/vtebench) 0.3.1, milliseconds for each sample (less is
better), December 2026. All had a window of 100x28 characters on a virtual X server (Xvfb), with
OpenGL done by the processor and with limited memory and processor time. **On a real graphics card
the numbers are different; that hasn't been measured yet.**

| Test                  | NexoTerminal | Alacritty 0.17 | kitty 0.51 | Xfce Terminal | xterm 412 |
|-----------------------|-------------:|---------------:|-----------:|--------------:|----------:|
| cursor_motion         |          8.2 |            8.4 |       13.2 |          64.5 |     222.4 |
| dense_cells           |         12.3 |           13.6 |       18.5 |          93.8 |     158.9 |
| light_cells           |          3.1 |            8.9 |        9.0 |          68.6 |     140.4 |
| medium_cells          |          6.9 |            9.4 |       10.3 |          64.7 |     312.0 |
| sync_medium_cells     |          7.2 |            9.5 |       15.6 |          64.5 |     310.0 |
| unicode               |         11.0 |            7.9 |      132.5 |          76.9 |     520.5 |
| scrolling             |        143.7 |          134.3 |      147.3 |         247.5 |     252.5 |
| scrolling_fullscreen  |          6.9 |           10.1 |        7.8 |          29.9 |      29.8 |
| bottom_region         |        156.6 |          132.8 |      171.5 |         222.8 |     138.4 |
| bottom_small_region   |        149.1 |          133.0 |      175.5 |         226.4 |     138.4 |
| top_region            |        154.0 |          134.1 |      177.2 |         238.8 |     137.4 |
| top_small_region      |        148.3 |          132.5 |      176.0 |         230.4 |     137.2 |

[esctest2](https://github.com/ThomasDickey/esctest2), as xterm at VT level 4: 453 tests pass, 99
fail, 43 are known bugs of the suite. It ran on the terminal without its window (`vt-host`), which
may read the screen back. What fails is mostly left out on purpose: programs can't move or resize
the window or read its title, and there are no 132 column mode, conformance levels or special
colours.

`cmake --build build/default --target vt-host vt-speed` builds the program for esctest
(`vt-host COLUMNS ROWS COMMAND...`) and one that measures the terminal without a window.

## Not there yet

- Ligatures, and emoji joined from several.
- Pictures (Sixel, the protocol of kitty), split windows, the clipboard for programs (OSC 52).

## Building

It needs [NTK](https://github.com/Nexoniarz/novatoolkit), FreeType, Fontconfig, HarfBuzz, libepoxy,
and the source of NexoDesktopEnvironment next to this folder (or `-DNDE_DIR=...`) for what the
programs share.

```
nix develop path:.
cmake --preset default && cmake --build --preset default
ctest --preset default
```

The tests also need NexoWM and nexo-settingsd, built in the folders next to this one. They use an X
server and a bus of their own.

## Translations

`po/<language>.po`; after changing texts: `cmake --build build/default --target update-translations`.

## License

Apache-2.0

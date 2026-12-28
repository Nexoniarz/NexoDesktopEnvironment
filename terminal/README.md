# NexoTerminal

The terminal of the Nexo Desktop Environment. Made by Nexoniarz.

- The letters are drawn by the graphics card: one OpenGL 3.3 call for the whole window. Without
  OpenGL 3.3 it draws in software by itself.
- A thread for each program reads and interprets its output, so the window stays usable while
  something prints without end.
- Tabs, and terminals beside and above each other in a tab; search, links, a history of up to a
  million lines.
- 16 million colours, all kinds of underlines, wide and combined characters, ligatures, colour emoji
  (also those joined from several), lines and boxes that join exactly.
- Pictures: Sixel and the graphics protocol of kitty.
- A see-through background (with a compositing manager and OpenGL), or a picture.
- Every shortcut can be changed.
- Follows the theme of the desktop, also while it runs.

It needs X11. There is no Wayland version.

## Keys

As they are at first; all of them, and more actions, are in the preferences.

| Keys                                        | What they do                                 |
|---------------------------------------------|----------------------------------------------|
| Ctrl+Shift+C, Ctrl+Shift+V                  | Copy, paste                                  |
| Shift+Insert, middle button                 | Paste what is marked                         |
| Ctrl+Shift+A                                | Select all                                   |
| Ctrl+Shift+F, G, H                          | Search; further down, further up             |
| Ctrl+Shift+T, Ctrl+Shift+N                  | New tab, new window                          |
| Ctrl+Shift+E, Ctrl+Shift+O                  | Split to the right, below                    |
| Alt+arrows, Ctrl+Shift+P                    | Go to the terminal there, to the next one    |
| Ctrl+Shift+arrows, or drag the border       | Move the border between terminals            |
| Ctrl+Shift+X                                | Only this terminal of the tab, and back      |
| Ctrl+Shift+W, Ctrl+Shift+Q                  | Close the terminal, the window               |
| Ctrl+Shift+D                                | Open the closed tab again, in its folder     |
| Ctrl+Tab, Ctrl+Page Down; Alt+1 ... Alt+9   | Next tab; a tab by its number                |
| Ctrl+Shift+Tab, Ctrl+Page Up                | Previous tab                                 |
| Ctrl+Shift+Page Up, Page Down               | Move the tab                                 |
| Shift+Page Up, Page Down, Home, End         | Move through the history                     |
| Ctrl+plus, Ctrl+minus, Ctrl+0               | Larger, smaller, usual letters               |
| Ctrl+Shift+M, F11                           | Menu bar, full screen                        |
| Ctrl+click                                  | Open a link                                  |
| Shift with the mouse                        | Mark text when a program uses the mouse      |

Keys that have nothing to do go to the program: Alt+Left does when there is no terminal on the left.

## Options

`nexo-terminal [--working-directory=PLACE] [--title=TEXT] [-e COMMAND [ARGUMENT]...]`

`NEXO_TERMINAL_RENDERER=software` turns OpenGL off.

The preferences are in the menu, and in `~/.config/nexo/terminal.conf`, which has every option with
its value after the first change:

```
font = JetBrains Mono
ligatures = yes
colours = night
ground = see-through
opacity = 85
key.split-right = Ctrl+Shift+E F9
```

`colours`: `auto` (like the desktop), `dark`, `light`, `black`, `night`, `paper`, or `own` with
`text-colour`, `ground-colour`, `cursor-colour` and `colour-0` to `colour-15`.

### What programs may do

They may show pictures, make text a link (only to web pages, files and FTP) and write to the
clipboard; each can be turned off. They can't read the clipboard, and pictures only come through the
terminal, never from a file that a program names.

## How fast, and how complete

[vtebench](https://github.com/alacritty/vtebench) 0.3.1, milliseconds for each sample (less is
better), December 2026. All had a window of 100x28 characters on a virtual X server (Xvfb), with
OpenGL done by the processor and with limited memory and processor time. **On a real graphics card
the numbers are different; that hasn't been measured yet.**

| Test                  | NexoTerminal | Alacritty 0.17 | kitty 0.51 | Xfce Terminal | xterm 412 |
|-----------------------|-------------:|---------------:|-----------:|--------------:|----------:|
| cursor_motion         |          8.2 |            8.3 |       13.2 |          64.5 |     222.4 |
| dense_cells           |         12.5 |           13.8 |       18.5 |          93.8 |     158.9 |
| light_cells           |          3.1 |            8.3 |        9.0 |          68.6 |     140.4 |
| medium_cells          |          7.1 |            9.1 |       10.3 |          64.7 |     312.0 |
| sync_medium_cells     |          7.2 |            9.3 |       15.6 |          64.5 |     310.0 |
| unicode               |         14.9 |            7.7 |      132.5 |          76.9 |     520.5 |
| scrolling             |        145.3 |          138.5 |      147.3 |         247.5 |     252.5 |
| scrolling_fullscreen  |          7.0 |            9.7 |        7.8 |          29.9 |      29.8 |
| bottom_region         |        157.6 |          140.1 |      171.5 |         222.8 |     138.4 |
| bottom_small_region   |        148.9 |          138.9 |      175.5 |         226.4 |     138.4 |
| top_region            |        157.7 |          139.2 |      177.2 |         238.8 |     137.4 |
| top_small_region      |        153.0 |          140.0 |      176.0 |         230.4 |     137.2 |

[esctest2](https://github.com/ThomasDickey/esctest2), as xterm at VT level 4: 453 tests pass, 99
fail, 43 are known bugs of the suite. It ran on the terminal without its window (`vt-host`), which
may read the screen back. What fails is mostly left out on purpose: programs can't move or resize
the window or read its title, and there are no 132 column mode, conformance levels or special
colours.

`cmake --build build/default --target vt-host vt-speed` builds the program for esctest
(`vt-host COLUMNS ROWS COMMAND...`) and one that measures the terminal without a window.

## Not there yet

- Of kitty's graphics: animations, placeholders of Unicode, pictures from files or shared memory.
- Tabs that are moved to another window; copying with colours.
- Text is always UTF-8.

## Building

It needs [NTK](https://github.com/Nexoniarz/novatoolkit), FreeType, Fontconfig, HarfBuzz, libepoxy,
libpng, zlib, and the source of NexoDesktopEnvironment next to this folder (or `-DNDE_DIR=...`) for what the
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

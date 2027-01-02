<img src="common/logos/org.nexodesktop.NDE.svg" width="96" align="right" alt="The logo: a ribbon folded into an N">

# Nexo Desktop Environment

All of NDE in one place. Made by Nexoniarz.

NDE is a desktop for X11, made for [XPrism](https://github.com/XPrismOrg/xserver) and
[XLibre](https://github.com/X11Libre/xserver). Its layout follows Windows 8.1, its look is
[ReliefUI](https://github.com/Nexoniarz/ReliefUI), and its programs use
[NTK](https://github.com/Nexoniarz/novatoolkit).

| Folder          | What it is                                                                  |
|-----------------|-----------------------------------------------------------------------------|
| `wm`            | [NexoWM](wm/README.md), the window manager, and nexo-compositor             |
| `login`         | [NexoLogin](login/README.md), the login manager and the lock screen         |
| `settings`      | [NexoSettings](settings/README.md), the settings program                    |
| `files`         | [NexoFiles](files/README.md), the file manager                              |
| `terminal`      | [NexoTerminal](terminal/README.md)                                          |
| `taskbar`, `desktop`, `notifications`, `screenshot`, `viewer`, `monitor`, `calculator`, `screensaver`, `session`, `settingsd` | Below           |
| `common`        | What they share                                                             |
| `tests`         | Tests of the parts below, and what all tests start: an X server and a bus   |

Each is a program of its own when it runs: when one crashes, the others stay.

## nexo-notify

Shows the notifications of all programs (`org.freedesktop.Notifications`): white popups in
the top right corner.

- A click goes to the program, on whatever workspace its window is.
- When there is something to choose, a click slides the popup open and shows the choices.
- The cross or a right click takes it away; under the pointer it doesn't time out.
- Critical ones have a red light and stay until they are closed.
- Up to four show at a time; the others wait for their turn.
- What nobody has clicked away is kept for the taskbar's clock, also what comes during "do not disturb": the last 50, only
  in memory. Unimportant ones, and those a program calls passing, are not.

## nexo-taskbar

The bar at an edge of the screen.

- Start, or the Super key alone, opens the start screen. A right click on it has the desktop,
  sleep, restart, shut down and the programs in menus.
- The start screen has your picture and name; a click there leads to the settings of the account, locks the screen, lets
  somebody else log in beside you (with NexoLogin), and logs out.
- Pinned programs come first, then the others that run. What runs is a key that stands up,
  the one in use is pressed and has a long light. Windows of one program share a button.
- A click starts, shows or minimizes; the middle key starts another one; the right one opens
  a menu with the program's own actions, and to pin, unpin and close. Pinned ones are dragged
  into another order.
- A right click on an empty place arranges the windows (cascade, stacked, side by side) and has
  the settings of the bar. A click on the clock opens a calendar, and above it the notifications nobody has seen; a red
  light in its corner tells that there are new ones. A click on one goes to its program, or starts it.
- It is at the bottom, the top, the left or the right, normal or small. It is always shown, hides
  when a window needs the room, or hides whenever it isn't in use. What is left then is a line of
  two pixels that brings it back; so do the quick settings and windows that want attention.
- The weather, once a place is chosen in the settings program: the degrees on the bar, and with a
  click the next hours and the week. Forecasts are from [Open-Meteo](https://open-meteo.com)
  (CC BY 4.0). Places come from [OpenStreetMap](https://www.openstreetmap.org/copyright) (ODbL)
  through [Photon](https://photon.komoot.io), which knows villages and hamlets too. Without a place
  nothing is asked; with one, only its coordinates are sent, rounded to about a kilometre.
- The tray takes both kinds of icons: StatusNotifierItem with its menus, and the older ones that
  are windows (XEMBED). Icons that ask not to be seen wait behind the arrow.
- The narrow key at the right edge shows the desktop.
- Icons come from the icon theme set in your system. The pinned programs are in
  `~/.config/nexo/taskbar.conf`.

The start screen covers the whole screen:

- Tiles in four sizes, coloured like their icons or as you choose with a right click.
- Typing searches at once, Enter starts the first one found. Below are all programs by category.
- The button with the circles has patterns and colours for the background.
- Hold or pull a tile with the mouse to move it. It stays where you put it, and free places stay free; only a tile
  that is in its way changes places with it or goes to the nearest free one. Signs on the tiles remove them and change their
  size. A click beside them, "Done" or Escape ends that.
- The tile of the desktop, Escape, Super or another window that comes up close it. All of it is in `~/.config/nexo/start.conf`.

It floats with round corners, or fills the edge of the screen: its menu and the settings program
switch that. The keys for volume and brightness work everywhere; those for players go to the one
that plays (MPRIS).

What changes is told for a moment at the bottom of the screen: how loud it is, whatever changed
it, another output for the sound, networks, Bluetooth and USB devices (libudev) and disks that
come and go. These, notifications and presses of buttons also make short sounds, which the page
"Sound" of the settings switches off.

The quick settings are a panel at the right edge. The network and sound icons beside the clock
open it, and so does Super+A; the wheel over them changes the volume.

- Wi-Fi (NetworkManager): on and off, and the list of networks, with a password where one is
  needed. Bluetooth (BlueZ): on and off, and the paired devices with their batteries.
- Night light and "do not disturb", kept by nexo-settingsd.
- The volume (PulseAudio or PipeWire), and the brightness of a laptop's screen (logind).
- The microphone, and the batteries of the computer, mice, keyboards, headsets and so on (UPower). NDE itself asks
  devices behind a Logi Bolt receiver (it needs the rule for udev in `common/data`) and headphones by Edifier.
  The first two are also beside the clock, with their percentage.
- A battery that is nearly empty is told about once, with a notification.
- "Connect" for a Bluetooth device looks for it too when it doesn't answer at once, for up to 40 seconds. A device whose
  connection breaks is brought back, and a notification says why it was lost, as far as that is known.
- Red signs beside the clock tell that a program uses the microphone (PulseAudio) or the camera
  (the open files in `/proc`, so only on Linux and only the user's own programs). Who looks at the
  screen can't be shown: X11 has no record of it.
- What the computer doesn't have isn't shown. "All settings" appears when the settings program is
  installed (`org.nexodesktop.Settings.desktop`; it is given a page, such as `--page=network`).

## nexo-screenshot

`nexo-screenshot` (the Print key) takes a picture of the screen and shows it in a window:

- Pen, marker, line, arrow, rectangle, ellipse, text, numbers, and blocks that make a part unreadable, in eight colours
  and three widths. The keys 1 to 0 choose them; Shift keeps lines straight, and squares square.
- The first tool chooses a part (Enter cuts the picture to it, Ctrl+C copies only that) or something that was drawn, to
  move it, give it another colour, or remove it. Ctrl+Z and Ctrl+Y undo and redo.
- Ctrl+C copies the picture as it is seen. It stays on the clipboard when the window is closed, and large ones go in
  pieces (INCR). Ctrl+S saves it among the pictures, Ctrl+Shift+S elsewhere, as PNG.
- "New picture" takes another one: the screen, one monitor, the active window or a part, at once or after some seconds.

With `--area` the screen gets darker, and a rectangle is drawn over the part that is wanted; a click takes the window there.
The rectangle stays to be moved and resized, with the mouse or the arrows (Shift resizes, Ctrl goes further), until Enter, a
double click or the key "Take it". The keys below it also begin again, open the editor, or wait for some seconds and take the
same place as it is then. Taking it at once is a setting.

With `--screen`, `--monitor`, `--window` or `--area` there is no window: the picture
goes to a file in the folder `Screenshots` of the user's pictures (`--output=FILE`: to another one) and onto the clipboard,
and a notification opens or edits it. NexoWM does that with Super+Print, Alt+Print and Shift+Print. `--delay=SECONDS` waits
first, and `--edit=FILE` draws on a picture that there is already, as nexo-viewer's menu does.

## nexo-viewer

Shows pictures: PNG, JPEG, GIF, WebP, AVIF, TIFF, BMP, SVG, PPM, PGM, PBM, PAM, QOI, ICO and XPM. Files and the desktop open them with it.

- Started by itself, or with a folder, it shows the folders and their pictures to browse: with the view, the way to the
  folder, the places and the bookmarks of nexo-files, whose menu has "Browse the pictures" in return. Enter opens a
  picture, Escape or G goes back to the others, Backspace to the folder above; Ctrl+Plus and Ctrl+Minus change the size.
- The arrow keys, the space bar and the keys below go to the others in the folder, "photo 2" before "photo 10".
- The wheel makes it larger at the pointer, the mouse moves it; 0 shows all of it, 1 its own size.
- Photos are the right way up, as the camera says; R turns them further, only for looking: the file stays as it is.
- Two clicks, F or F11 fill the screen. Delete moves the file to the trash. The menu opens it with another
  program, shows it in its folder, or makes it the background.
- GIF, WebP and AVIF move, if all of it fits into 768 MiB. Of a TIFF the first page is shown.

## nexo-monitor

The task manager; Ctrl+Shift+Escape opens it, and so does a right click on the taskbar.

- Processes: programs with all that belongs to them, what runs in the background, and the system's. The more one uses, the
  stronger its colour; a click on a column sorts by it. "Not responding" is what doesn't answer for five seconds.
- "End task" (Delete) closes the windows as their own button does, so a program can ask what to save; one without a window
  gets SIGTERM. What is still there after four seconds can be ended by force. What belongs to others is ended through
  `pkexec`, and before a part of the desktop itself there is a question.
- A right click also pauses a program, lowers its priority, and shows its file.
- Performance: the last minute of the processor (or of each), the memory, drives, networks and graphics cards. AMD's cards are
  read from the kernel, NVIDIA's through their driver's library if it is there; cards that sleep are not woken up. Intel's
  have no figures yet.
- The memory of a process is what it doesn't share. How much each uses the network, only the administrator could see.
- It reads `/proc` and `/sys`. On other systems it asks `ps`, and shows only processes and the memory.

## nexo-calculator

- Calculates what one writes, `2sin(30) + √2`, with 50 decimal digits (32 are shown), so 0.1 + 0.2 is 0.3. The result is there
  while one writes; Enter keeps it in the history, which is gone with the window. `ans` is the last result, `a = 5` keeps a
  value, and a fraction is shown for what is one.
- `2pi` and `1/2pi` multiply as if `×` were written: the latter is π/2. `200 + 10%` is 220. Where numbers have a comma, `;` is
  between the values of a function; a point is read too.
- Programmer: whole numbers of 8 to 64 bits in bases 16, 10, 8 and 2, with every bit to turn over. In base 10 they have a sign.
- Graph: up to 24 functions of x, each with a colour that hides and shows it; the wheel makes it larger at the pointer, which reads the values.
- Units: an amount, or a calculation, in all units of its kind. No currencies: these would have to be asked for on the network.
- `nexo-calculator --evaluate "2^64"` prints the result, with angles in radians.
- [libmpdec](https://www.bytereef.org/mpdecimal/) (BSD 2-clause) has the decimal numbers.

## nexo-desktop

The wallpaper, and the files and disks on the desktop.

- A right click chooses the background: a picture (PNG, JPEG, GIF, BMP, SVG) and how it fits, or one
  of the patterns of the start screen in a colour.
- The disks: the file system, those in the computer, sticks and memory cards. One that isn't mounted
  is pale; two clicks mount and open it, and its menu unmounts it. An encrypted one has a lock on it
  and asks for its passphrase. They come from UDisks. The home folder and the trash can be there too;
  the settings ("Background") and the desktop's menu say which of all these are shown.
- The files of the desktop folder (`XDG_DESKTOP_DIR`) with the icons of their types. Two clicks
  or Enter open one with the program set for its type (`mimeapps.list`).
- A program's `.desktop` file is one only when it is executable or a link to an installed one.
  Others are shown as the files they are: a download can't pose as something else.
- Files can be dragged to other places, where they stay (`~/.config/nexo/desktop.conf`); "Arrange
  the icons" puts them in order again.
- F2 changes a name in its place, Delete moves the file to the trash, and the menu makes a new
  folder. Nothing is ever overwritten. Copying is for the file manager, NexoFiles.

## nexo-session

The whole desktop: what a display manager runs ("Nexo Desktop Environment" in its list), or `startx`
with `exec nexo-session` in `~/.xinitrc`.

- Starts NexoWM, nexo-compositor, nexo-settingsd, nexo-clipboard, nexo-desktop, nexo-taskbar, nexo-notify, nexo-polkit-agent and nexo-pads, and what the system and
  the user want started with it (`autostart` folders).
- What crashes is started again; what keeps crashing stays off. When that is the window
  manager, the programs go on and a screen (`nexo-rescue`) offers to try again or to log out.
- What hangs is started again, too: the parts tell the session every two seconds that their event loop goes on, and one
  that is silent for eight is ended (with SIGABRT, so a core file shows where it was stuck). How much of the processor it takes
  doesn't matter. While the whole computer or the X server stands still, nobody is ended. `NEXO_SESSION_PATIENCE` has
  other seconds; with 0 it waits forever, as for a debugger. nexo-lock-watch is left alone, as it guards the locked screen.
- "Log out" ends everything in order.
- The logo is the icon `org.nexodesktop.NDE`, also as `org.nexodesktop.NDE-symbolic`. For a terminal:
  `fastfetch --logo /usr/share/nde/NDE.txt --logo-color-1 blue --logo-color-2 magenta --logo-color-3 red`.
- It starts a session bus when there is none, and refuses to start on a display where another
  desktop runs.

## nexo-pads

Controllers for games (Xbox, PlayStation, Nintendo and others that the kernel knows as gamepads).

- Home twice makes one a mouse, and a game controller again: the left stick moves the pointer, the
  right one scrolls. What its keys do is in profiles, one for each controller, on the page
  Controllers of the settings; they are kept in `~/.config/nexo/pads.conf`.
- A keyboard on the screen for the mouse, a finger or a controller (the key at the top, or
  "On-screen keyboard" among the programs). It has the letters of the layout in use.
- Home held for two and a half seconds brings the overlay: `nexo-settings --overlay`. It comes down
  from the top edge over the game, with the time, the batteries, and at the left three kinds of
  pages: the settings, with the quick ones first; functions, which are what plays (to wind in),
  programs to start by their kinds, the open windows and pictures of the screen; and others, which
  are how busy the computer is and the way out. The cross or the left stick goes about, the shoulder
  keys go to the next page, the triggers to the next kind, and Home sends it away.
- While one is a mouse, games don't hear it, except for those that read it past the kernel's
  input devices. Otherwise nexo-pads only listens to Home. Keys aren't changed for games.
- Playing counts as being there: no screensaver, no locked screen.
- Batteries of controllers are always on the taskbar.
- Needs libudev and the kernel's input devices (Linux, FreeBSD); elsewhere there are no controllers,
  only the keyboard.

## nexo-screensaver

Ribbons, bubbles, stars, fireworks, tiles, the logo, a clock or the user's pictures, on all monitors,
until somebody presses a key or moves the mouse. `nexo-lock-watch` starts it when nobody has been
there for a while; the locked screen shows the same one by itself, and stays locked below it.

- The screensavers of XScreenSaver are offered as well when it is installed, and programs that the
  user adds (`~/.local/share/nexo/screensavers`). They get the number of the window to draw into,
  as `-window-id` and as `XSCREENSAVER_WINDOW`.
- `--style=clock` shows that one now, `--list` has the names of all.
- Films keep it away: their players ask for that.

## nexo-clipboard

- Keeps what was copied when its program ends: texts, formatted texts, lists of files, and pictures
- A program that asks for it (`SAVE_TARGETS`) has everything kept, also its own formats
- What password managers mark as secret is never read
- Only in memory, at most 64 MiB of the last thing
- Super+V (`nexo-clipboard --history`) shows what was copied before: up to 40 texts, lists of files and pictures of at most
  8 MiB each, 32 MiB together. Enter or a click puts one on the clipboard again, Delete forgets it
- It forgets by itself after an hour, or the time chosen in the settings, and at the end of the session. Switched off there,
  it forgets all at once and remembers nothing. What a program takes from the clipboard on purpose, as password managers do,
  is forgotten too
- The window asks for it on the session bus as `org.nexodesktop.Clipboard`, a name that sandboxed programs don't get at

## nexo-polkit-agent

- Asks for the password when a program needs more rights: `pkexec`, installing software, mounting disks of the computer
- Says what it is for; with several administrators there is a choice whose password to give
- Answers only to polkit itself, and gives the password only to polkit's own helper, through its socket or as a program.
  Where that is somewhere else, `--helper FILE` or CMake's `NDE_POLKIT_HELPER` says so
- Fingerprints and other ways that PAM knows work too

## nexo-portal

The part of [xdg-desktop-portal](https://flatpak.github.io/xdg-desktop-portal/) for this desktop, which programs from
Flatpak and others ask. It is started when it is needed.

- Tells them whether the theme is dark, and the accent colour; changes too
- The window for opening and saving files is that of nexo-files, with its places, tabs, thumbnails and search;
  the programs of the desktop open the same one
- What it doesn't have, such as pictures of the screen and printing, is left to xdg-desktop-portal-gtk if it is installed
- The additional choices that a program may want in a file window aren't shown; the program gets its own defaults

## nexo-settingsd

Keeps the settings that several programs share, on the session bus as `org.nexodesktop.Settings`,
so that the quick settings, the settings program and whoever else always show the same. They are
ordinary D-Bus properties, with a signal for each change:

| Property                | Type | Meaning                                        |
|-------------------------|------|------------------------------------------------|
| `NightLight`            | `b`  | Warmer colours on all monitors                 |
| `NightLightTemperature` | `u`  | How warm, 2000 to 6500 kelvins (default: 4000) |
| `DoNotDisturb`          | `b`  | Only critical notifications are shown          |
| `MutedPrograms`         | `s`  | Whose notifications aren't shown at all: `org.kde.kate;My%20program` |
| `Wallpaper`             | `s`  | Path of a picture; empty: the pattern          |
| `WallpaperOf`           | `s`  | Pictures of single monitors: `DP-1=/a%20b.png;HDMI-1=/c.png` |
| `WallpaperEvery`        | `u`  | Minutes until the next picture; 0: never       |
| `WallpaperFolder`       | `s`  | Where that is from; empty: beside this picture |
| `WallpaperShuffled`     | `b`  | In no order                                    |
| `Theme`, `Accent`, `Corners` | `s` | `light`, `dark`, `oled`; `blue`, … or `#12ab34`; `square`, `soft`, `round` |
| `Style`                 | `s`  | A theme of NTK by its id, or a palette (`colours-…`) |
| `StyleCorners`          | `s`  | `square`, `soft` or `round` for other styles than ReliefUI; empty: their own |
| `Font`, `FixedFont`     | `s`  | Families; empty: those of the style            |
| `ClearText`             | `b`  | Black letters on light grounds, white ones on dark, in every style |
| `CursorTheme`           | `s`  | Folder name of the pointer's theme; empty: as before |
| `CursorSize`            | `u`  | Its size in pixels, up to 256; 0: as before    |
| `ScreenOffAfter`        | `u`  | Minutes without input until the screen goes dark; 0: never |
| `SleepAfter`            | `u`  | The same until the computer sleeps             |
| `Screensaver`           | `s`  | `ribbons`, `clock`, `xscreensaver:glmatrix`, …; empty: none |
| `ScreensaverAfter`      | `u`  | Minutes without input until it comes; 0: never |
| `ScreensaverPictures`   | `s`  | The folder for `pictures`                      |
| `ViewerGround`          | `s`  | Behind pictures in the viewer: `theme`, `light`, `dark`, `checks` |
| `ScreenshotShow`        | `s`  | In a window to draw on: `usual` (Print alone), `always`, `never` |
| `ScreenshotAdjust`      | `b`  | A part of the screen can be moved and resized before it is taken |
| `ScreenshotDelay`       | `u`  | Seconds until the picture is taken, up to 60   |
| `LockAfter`             | `u`  | Minutes without input until the screen is locked; 0: never |
| `LockOnSleep`           | `b`  | Locks the screen before the computer sleeps    |
| `LockBackground`        | `s`  | Behind the time and the password: `desktop` (the wallpaper), `picture` or `colour` |
| `LockPicture`           | `s`  | The file for `picture`                         |
| `LockBlur`              | `b`  | That picture is blurred behind the password    |
| `LockAtLogin`           | `b`  | The login screen shows it too                  |
| `ClipboardHistory`      | `b`  | Remembers what was copied                      |
| `ClipboardForget`       | `u`  | Minutes until it is forgotten; 0: at the end of the session |
| `WallpaperFit`          | `s`  | `fill`, `fit`, `center`, `stretch`, `tile`     |
| `WallpaperPattern`      | `s`  | `plain`, `waves`, `ribbons`, `rings`, …        |
| `WallpaperColour`       | `s`  | `none`, `blue`, `green`, `amber`, …            |
| `DesktopIcons`          | `b`  | Files are shown on the desktop                 |
| `TaskbarEdge`           | `s`  | `bottom`, `top`, `left`, `right`               |
| `TaskbarSeconds`        | `b`  | The clock shows seconds                        |
| `TaskbarWorkspaces`     | `b`  | A dot on the bar for each workspace            |
| `StartMotion`           | `s`  | All programs come from `below`, the `side` or `nowhere` |
| `StartWorkspaces`       | `b`  | Start shows the workspaces, to go there        |
| `StartFiles`, `StartStore` | `b` | The search on Start finds files; programs from Flatpak |
| `StartLive`             | `b`  | Tiles show what is new: songs, notifications, the date |
| `TaskbarMusic`          | `b`  | What plays is on the bar, to wind in           |
| `OverlayMusic`          | `b`  | What plays has a page in the overlay           |
| `TaskbarHiding`         | `s`  | `never`, `smart`, `always`                     |
| `TaskbarSmall`, `TaskbarFloats` | `b` | A thinner bar; with room around it      |
| `WeatherPlace`          | `s`  | `49.75;19.97;Name;Region`; empty: no weather   |
| `WeatherFahrenheit`     | `b`  | Degrees Fahrenheit and miles                   |
| `Displays`              | `s`  | Where the monitors stand, their resolutions and scales |
| `ColourProfiles`        | `s`  | `DP-1=/a/profile.icc;…`, with `%` escapes      |
| `MouseSpeed`            | `u`  | 0 to 200; 100 is the speed of the mouse itself |
| `KeyboardLayout`        | `s`  | Such as `pl`; empty: what the X server has     |
| `KeyRepeatDelay`, `KeyRepeatRate` | `u` | Milliseconds, and letters a second    |

The switches `MouseAcceleration`, `MouseNaturalScrolling`, `MouseLeftHanded`, `TouchpadTapping` and
`TouchpadNaturalScrolling` work with libinput's driver. What nobody has changed is left as the X
server has it, and devices that are plugged in later get the same.

Programs of others get the look of the desktop as well:

- GTK 2, 3 and 4: a theme made of ReliefUI's colours and corners in `~/.themes`, told through
  XSETTINGS, so running programs change too. GTK 2 draws it with its engine "pixmap", which comes
  with it. Programs with libadwaita get the colours when they start, through
  `~/.config/gtk-4.0/gtk.css`. If the user has such a file, for GTK 3 or 4, ours are added at its end
  and taken out when the session ends.
- Qt 5 and 6: colours for qt5ct, qt6ct and KDE's programs, also for those that have chosen a colour
  scheme of their own. `nexo-session` sets
  `QT_QPA_PLATFORMTHEME=qt5ct` if it isn't set; without one of these plugins Qt doesn't follow.

Palettes, ready ones and the user's own, are theme files of NTK with nothing but colours
(`~/.local/share/ntk/themes/colours-*.theme.json`), so all of this gets them as well. The settings
make them from six colours, or read a colour scheme of KDE (`*.colors`).

`GtkTheme`, `QtColours`, `IconTheme` and `CursorTheme` choose something else. The lines in the files of qt5ct, qt6ct
and KDE are only borrowed: `~/.config/nexo/borrowed-lines` has what was there before, and it goes
back when the session ends, or with the next session after a crash. What the user has changed
meanwhile stays, and files that are links aren't touched.

It is started when it is needed. The file is `~/.config/nexo/settings.conf`.

## Build

NTK is taken from an installation, or from `../../novatoolkit/build` (or `-DNTK_DIR=...`); build it first.

```sh
nix develop path:.     # or install what the CMakeLists.txt files ask for
cmake --preset default
cmake --build --preset default
ctest --preset default -j$(nproc)
```

| Preset     | For                                                            |
|------------|----------------------------------------------------------------|
| `default`  | Using it: optimized                                            |
| `dev`      | Working on it: not optimized, builds fastest                   |
| `sanitize` | Testing: AddressSanitizer and UBSan                            |

One program is `cmake --build --preset dev --target nexo-files`. ccache and mold are used when they are
installed. `-DNDE_PRECOMPILE=OFF` builds without precompiled headers, which shows an `#include` that is missing.

The tests run on an X server and a bus of their own, never in the session in use. `NDE_TEST_XSERVER` and
`NEXOWM_TEST_XSERVER` name another Xvfb. Those of the login manager need user namespaces, and are skipped without. So are the ones with
several monitors, which start X.Org's own server in a sandbox (`tests/monitors_server.sh`).

To try one in the session you use, until you press Ctrl+C:

```sh
build/default/taskbar/nexo-taskbar
build/default/notifications/nexo-notify --replace
notify-send "Hello" "It works" --action=yes=Yes --action=no=No
```

## On NixOS

```nix
inputs.nde.url = "github:Nexoniarz/NexoDesktopEnvironment";
# in a module:
imports = [ inputs.nde.nixosModules.default ];
services.xserver.desktopManager.nde.enable = true;     # the desktop, for any login manager
services.displayManager.nexo-login.enable = true;      # NexoLogin
services.displayManager.nexo-login.settings = { };     # lines for its login.conf
```

`nix build` makes the package alone. `nix flake check` starts whole computers in virtual machines: one logs in with a
password and by itself, starts programs, locks the screen, lets somebody else in
meanwhile, and logs out.

## Translations

The programs with a folder `po` have texts of their own; the others share the one here. Add the language to
`po/LINGUAS` and translate the `.pot` file as `po/<language>.po`. After changing texts: `cmake --build --preset default --target update-translations`.

## License

[Apache-2.0](LICENSE). NTK is under the LGPL 2 with exceptions that allow static linking.

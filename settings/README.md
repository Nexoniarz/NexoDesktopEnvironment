# NexoSettings

The settings program of the Nexo Desktop Environment. Made by Nexoniarz.

One window with a page for each of these:

| Page            | What it changes                                                      |
|-----------------|----------------------------------------------------------------------|
| `appearance`    | Theme, accent colour, how round the corners are, floating taskbar    |
| `background`    | Picture and how it fits, or pattern and colour; files on the desktop |
| `windows`       | NexoWM: what gets the keyboard, workspaces, snapping                 |
| `displays`      | Where the monitors stand, resolution, refresh rate, rotation         |
| `mouse`         | Speed, acceleration, direction of the wheel, buttons; touchpads      |
| `keyboard`      | Layout, and how a held key repeats                                   |
| `devices`       | Batteries (UPower), and who uses the microphone and the camera       |
| `default-apps`  | The programs for links and types of files, and the terminal             |
| `startup`       | What starts with the desktop (`autostart`)                           |
| `network`       | Wi-Fi: on and off, networks and their passwords (NetworkManager)     |
| `bluetooth`     | Bluetooth: on and off, paired devices (BlueZ)                        |
| `sound`         | Volume and microphone (PulseAudio or PipeWire)                       |
| `night-light`   | Warmer colours, and how warm                                         |
| `notifications` | Do not disturb                                                       |
| `about`         | Version and X server                                                 |

`nexo-settings --page=NAME` opens one of them.

The program keeps nothing itself. It talks to nexo-settingsd and to the system's services, as the
quick settings panel does, so a change in one shows in the other at once. Only what belongs to
others goes to their files: `nexowm.conf`, `mimeapps.list` and the `autostart` folder.

New settings for the displays go back by themselves after 15 seconds, unless somebody says that they
are fine.

## Not there yet

- Networks that need a user name (WPA Enterprise) and pairing new Bluetooth devices.
- Power, locking the screen, colour profiles, date and time, printers, shortcuts, a scale for each monitor.

## Building

It needs [NTK](https://github.com/Nexoniarz/novatoolkit), and the source of
NexoDesktopEnvironment next to this folder (or `-DNDE_DIR=...`) for what the programs share.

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

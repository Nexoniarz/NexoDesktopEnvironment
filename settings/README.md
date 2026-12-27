# NexoSettings

The settings program of the Nexo Desktop Environment. Made by Nexoniarz.

One window with a page for each of these:

| Page            | What it changes                                                      |
|-----------------|----------------------------------------------------------------------|
| `appearance`    | Theme, accent colour, how round the corners are, floating taskbar    |
| `background`    | Picture and how it fits, or pattern and colour; files on the desktop |
| `network`       | Wi-Fi: on and off, networks and their passwords (NetworkManager)     |
| `bluetooth`     | Bluetooth: on and off, paired devices (BlueZ)                        |
| `sound`         | Volume and mute (PulseAudio or PipeWire)                             |
| `night-light`   | Warmer colours, and how warm                                         |
| `notifications` | Do not disturb                                                       |
| `about`         | Version and X server                                                 |

`nexo-settings --page=NAME` opens one of them.

The program keeps nothing itself. It talks to nexo-settingsd and to the system's services, as the
quick settings panel does, so a change in one shows in the other at once.

## Not there yet

- Networks that need a user name (WPA Enterprise) and pairing new Bluetooth devices.
- Screens, keyboard, mouse, the start screen and the look of the programs.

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

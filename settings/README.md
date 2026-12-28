# NexoSettings

The settings program of the Nexo Desktop Environment. Made by Nexoniarz.

One window with a page for each of these:

| Page            | What it changes                                                      |
|-----------------|----------------------------------------------------------------------|
| `appearance`    | Theme, accent colour, corners; the look of GTK and Qt programs; icons; pointers; themes from an archive or a folder |
| `background`    | A gallery of pictures, one for each monitor, changing by itself; patterns and colours; files on the desktop |
| `lock`          | When the screen is locked (with `nexo-lock` of NexoLogin)            |
| `power`         | Dark screen and sleep when nobody is there, power profiles           |
| `date-time`     | Clock and time zone, through `timedatectl`                           |
| `printers`      | The usual printer and what waits, through CUPS                       |
| `shortcuts`     | NexoWM's keys, and commands of your own                              |
| `taskbar`       | Edge of the screen, hiding, small, floating                          |
| `weather`       | The place for the weather on the taskbar, down to hamlets; °C or °F  |
| `windows`       | NexoWM: what gets the keyboard, workspaces, snapping                 |
| `displays`      | Where the monitors stand, resolution, refresh rate, rotation         |
| `mouse`         | Speed, acceleration, direction of the wheel, buttons; touchpads      |
| `keyboard`      | Layout, and how a held key repeats                                   |
| `devices`       | Batteries (UPower), and who uses the microphone and the camera       |
| `default-apps`  | The programs for links and types of files, and the terminal             |
| `startup`       | What starts with the desktop (`autostart`)                           |
| `network`       | Wi-Fi, also hidden and Enterprise, cables, VPN, fixed addresses (NetworkManager and its `nmcli`) |
| `bluetooth`     | On and off, devices: finding, pairing, connecting, forgetting (BlueZ) |
| `sound`         | Outputs, microphones, sound cards, volume of each program (PulseAudio, PipeWire) |
| `night-light`   | Warmer colours, and how warm                                         |
| `notifications` | Do not disturb                                                       |
| `about`         | The computer and its software, to copy too; credits, license         |

`nexo-settings --page=NAME` opens one of them.

The program keeps nothing itself. It talks to nexo-settingsd and to the system's services, as the
quick settings panel does, so a change in one shows in the other at once. Only what belongs to
others goes to their files: `nexowm.conf`, `mimeapps.list` and the `autostart` folder.

The page `weather` asks the internet only when somebody searches there: Photon (OpenStreetMap) gets
what was typed.

`about` finds the graphics cards through Vulkan if it was there when this was built. The program
starts itself once more for that, as a broken driver should not take the window with it.

New settings for the displays go back by themselves after 15 seconds, unless somebody says that they
are fine.

## Not there yet

- Colour profiles, a scale for each monitor.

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

# NexoFiles

The file manager of the Nexo Desktop Environment. Made by Nexoniarz.

- Icons with small pictures of PNG and JPEG files, or a list with columns to order by.
- Nothing is overwritten: what is to be replaced goes to the trash. A move to another disk deletes
  the original only when all of it has been copied and written.
- Copying and moving go on in the background, with their progress and a key to stop them; what
  didn't work is told about, and the rest is done.
- The trash, with where things were and putting them back.
- Bookmarks (the same ones as GTK programs have), the folders of the user, and disks and sticks that
  are mounted with a click (through UDisks2). A right click on a place removes, unmounts or
  disconnects it.
- Drives in the network: Windows and NAS (SMB), SFTP, FTP, WebDAV and NFS, added with a form, found
  in the whole network, or typed as an address such as `smb://nas/music`. Passwords are not kept.
- Opens the terminal that the user has chosen in the settings.
- Cut, copy and paste, and drag and drop, also with other file managers.
- Follows the theme of the desktop, also while it runs.

It needs X11. There is no Wayland version.

The network needs gvfs with its program `gio` and `gvfsd-fuse`, and `wsdd` to find computers with
Windows; without `gio` it isn't shown. Files in the network get no small pictures, and what others
change there is seen with F5.

There are no tabs and no undo yet. It looks at a folder once
a second to see what others have changed: a new, removed or renamed file; not one that has only grown.

## Keys

| Keys                             | What they do                                 |
|----------------------------------|----------------------------------------------|
| Enter, double click              | Open                                         |
| Alt+Left, Alt+Right; side buttons | Back, forward                               |
| Alt+Up, Backspace                | To the folder above                          |
| Alt+Home                         | Home                                         |
| Ctrl+L                           | Type a path                                  |
| Ctrl+F                           | Filter by name                               |
| letters                          | To the file whose name begins so             |
| Ctrl+C, Ctrl+X, Ctrl+V           | Copy, cut, paste                             |
| Ctrl+A                           | Select all                                   |
| F2                               | Rename                                       |
| Delete, Shift+Delete             | To the trash; delete forever                 |
| Ctrl+Shift+N                     | New folder                                   |
| Ctrl+N, Ctrl+W                   | New window, close it                         |
| Ctrl+1, Ctrl+2                   | Icons, list                                  |
| Ctrl+H                           | Hidden files                                 |
| Ctrl+D                           | This folder in the list at the left          |
| Alt+Enter                        | Properties                                   |
| F5                               | Read the folder again                        |

## Options

`nexo-files [FOLDER | FILE | trash: | ADDRESS]...`

## Building

It needs CMake, Ninja, a C++20 compiler, NTK, D-Bus, libxcb and gettext, and the source of the Nexo
Desktop Environment next to it (or `-DNDE_DIR=...`) for what the programs share. With Nix,
`nix develop` has all but NTK.

```
cmake --preset default -DNTK_DIR=/path/to/novatoolkit/build
cmake --build --preset default
ctest --preset default
```

The preset `sanitize` builds with AddressSanitizer and UBSan. The tests start an X server and a bus
of their own, and need NexoWM.

## License

Apache-2.0; see `LICENSE`.

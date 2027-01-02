# NexoFiles

The file manager of the Nexo Desktop Environment. Made by Nexoniarz.

- Tabs, and two folders side by side.
- Other programs ask for files with the same window: through nexo-portal, or with `nexo-files --choose=open|folder|save`.
- Thumbnails of all kinds of pictures that nexo-viewer knows, and "Browse the pictures" opens a folder there.
- A "/" begins a path to type, also while files are chosen.
- Icons of six sizes with small pictures of PNG and JPEG files, icons with the names beside them, or
  a list with columns to order by; for all folders, or for each its own.
- What was done with files can be undone and done again: copying, moving, renaming, new files and the
  trash. Only what is deleted forever is gone.
- Finds files by their names, also in the folders below.
- All disks with their free space in one place ("Computer").
- Preferences for how it looks and behaves, and for every key.
- Nothing is overwritten: what is to be replaced goes to the trash. A move to another disk deletes
  the original only when all of it has been copied and written.
- Copying and moving go on in the background, with their progress and a key to stop them; what
  didn't work is told about, and the rest is done.
- On request each copy is read again and compared, and gets its name only when it is complete.
- The trash, with where things were and putting them back; files on other disks go to a trash there.
- Bookmarks (the same ones as GTK programs have), the folders of the user, and disks and sticks that
  are mounted with a click (through UDisks2). A right click on a place removes, unmounts or
  disconnects it.
- Drives in the network: Windows and NAS (SMB), SFTP, FTP, WebDAV and NFS, added with a form, found
  in the whole network, or typed as an address such as `smb://nas/music`. Passwords are not kept.
- Opens the terminal that the user has chosen in the settings.
- Cut, copy and paste, and drag and drop, also with other file managers. Files and folders are
  dropped onto folders, the places and the trash at the left, the folders of the path, and tabs.
  "Move to…" and "Copy to…" (Ctrl+Shift+X, Ctrl+Shift+C) ask for the folder.
- Shows files for other programs, such as browsers after a download (`org.freedesktop.FileManager1`).
- Follows the theme of the desktop, also while it runs.

It needs X11. There is no Wayland version.

The network needs gvfs with its program `gio` and `gvfsd-fuse`; without `gio` it isn't shown.
Computers with Windows are found by the file manager itself (WS-Discovery, UDP port 3702); a firewall
that keeps their answers out hides them, but their address can still be typed. Files in the network
get no small pictures unless the preferences say so, and what others change there is seen with F5.

It looks at a folder once a second to see what others have changed: a new, removed or renamed file;
not one that has only grown. Scripts and programs are opened, not run, unless the preferences say so.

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
| Ctrl+Z, Ctrl+Shift+Z             | Undo, do it again                            |
| Ctrl+Shift+N                     | New folder                                   |
| Ctrl+T, Ctrl+W, Ctrl+Shift+T     | New tab, close it, open it again             |
| Ctrl+Tab, Ctrl+Shift+Tab         | Next and previous tab                        |
| F3, F6                           | Two folders side by side, to the other one   |
| Ctrl+N, Ctrl+Q                   | New window, close it                         |
| Ctrl+1, Ctrl+2, Ctrl+3           | Icons, list, icons with names beside         |
| Ctrl++, Ctrl+-, Ctrl+0; Ctrl+wheel | Size of the icons                          |
| Ctrl+H, F9                       | Hidden files, the places at the left         |
| Ctrl+D                           | This folder in the list at the left          |
| F4                               | A terminal here                              |
| Alt+Enter                        | Properties                                   |
| F5                               | Read the folder again                        |
| Ctrl+,                           | Preferences, where all but letters and arrows can be changed |

## Options

`nexo-files [FOLDER | FILE | trash: | computer: | ADDRESS]...`

## Building

With the whole desktop, see the [README](../README.md) above; alone with
`cmake --build --preset default --target nexo-files`.

## License

Apache-2.0; see `LICENSE`.

# FTP server

Copies files between the SD card and a PC over your network, also while you play.

![Copying a file from the SD card during a game](../../docs/ftp.webp)

To install it and open the menu, see [Running a plugin](../../README.md#running-a-plugin).

## Copying files

1. Open the menu and press "Turn on".
2. Open an FTP program, like [FileZilla](https://filezilla-project.org), on a PC in the same network.
3. Enter the address, user name and password you see in the menu.

Keep the console awake until the files are copied.

FTP isn't encrypted, so only use it in a network you trust.

## Settings

- **Turn on with the console:** it takes about 30 seconds after the console starts.
- **Ask for a login:** without it, everyone in your network can open the SD card.
- **Folder:** FTP programs only see what's in this folder.
- **Read-only:** nobody can change or delete files on the SD card.
- **Connections at once:** FTP programs use several to copy more than one file at a time.
- **Disconnect when idle:** ends connections that nobody uses.

## If it doesn't work

If the menu says "Can't use port 5000", another plugin probably uses it. Choose a different port.

For anything else, look at `/logs/nx2-imgui-ftp.log`.

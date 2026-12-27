# FTP server

An FTP server for the SD card. It also runs while you play.

![FTP server settings with an example address and login](../../docs/ftp-menu.png)

[Copying files and choosing the folder that FTP programs can open](../../docs/ftp.webp) (earlier menu)

To install it and open the menu, see [Installing](../../README.md#installing).

## Copying files

1. Open the menu and press "Turn on".
2. Open an FTP program, like [FileZilla](https://filezilla-project.org), on a PC in the same network.
3. Enter the address, port, user name and password you see in the menu.

Keep the console awake until the files are copied. An upload that breaks off leaves a damaged file, so keep a copy of what you replace. Don't replace files of the game that is running.

Up to 12 connections work at once. FTP programs use one to browse, and one for each file they copy in parallel.

The server only has passive mode, and no TLS. Passwords and files aren't encrypted, so only use it in a network you trust.

## Settings

- **Turn on with the console:** the server starts about 30 seconds after the console.
- **Ask for a login:** without it, everyone in your network can open the SD card.
- **Folder:** the root folder for FTP programs. They can't leave it.
- **Read-only:** refuses uploads, and changing or deleting files.
- **Disconnect when idle:** ends connections that do nothing for this long.

## If it doesn't work

If the menu says "Can't use port 5000", another plugin probably uses it. Choose a different port.

For anything else, look at `/logs/nx2-imgui-ftp.log`.

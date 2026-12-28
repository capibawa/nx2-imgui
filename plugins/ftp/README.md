# FTP server

An FTP server for the SD card. It also runs while you play.

![Copying files and choosing the folder that FTP programs can open](../../docs/ftp.webp)

To install it and open the menu, see [Installing](../../README.md#installing).

## Copying files

1. Open the menu and press "Turn on".
2. Open an FTP program, like [FileZilla](https://filezilla-project.org), on a PC in the same network.
3. Enter the address, port, user name and password you see in the menu.

Keep the console awake until the files are copied. An upload that breaks off leaves a damaged file, so keep a copy of what you replace. Don't replace files of the game that is running.

Up to 12 connections work at once. FTP programs use one to browse, and one for each file they copy in parallel. "Connections" shows what each of them does, and can end them.

The server only has passive mode, and no TLS. Passwords and files aren't encrypted, so only use it in a network you trust.

## Settings

- **Turn on with the console:** the server starts by itself, about 30 seconds after the console.
- **Ask for a login:** without it, everyone in your network can open the shared folder.
- **Password:** "New" makes one with 8 digits. It's saved on the SD card as plain text.
- **Folder:** the root folder for FTP programs, at first the whole SD card. They can't leave it.
- **Read-only:** refuses uploads, and changing or deleting files.
- **Disconnect when idle:** ends connections that do nothing for this long, at first 5 minutes.

Changing the port, the login or the folder disconnects everyone.

## If it doesn't work

- **Can't use port 5000:** another plugin probably uses it. Choose a different port.
- **Check settings:** the server didn't start with the console, because its settings are invalid. The menu says which one it is. Correct it in `/config/nx2-imgui-ftp/config.ini` and [restart the plugin](../plugins/README.md). Until then, it doesn't save changes, so that nothing in the file is lost. "Turn on" still works, but if the folder is the invalid setting, choose one first.
- **Saved folder missing:** nothing changes until you choose another one.

For anything else, look at `/logs/nx2-imgui-ftp.log`.

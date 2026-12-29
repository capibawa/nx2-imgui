# FTP server

With this plugin you can copy files between the SD card and a PC over your network, also while you play.

![Copying files and choosing the folder that FTP programs can open](../../docs/ftp.webp)

To install it and open the menu, see [Installing](../../README.md#installing).

## Copying files

1. Open the menu and press "Turn on".
2. Open an FTP program, like [FileZilla](https://filezilla-project.org), on a PC in the same network.
3. Enter the address, port, user name and password you see in the menu.

Keep the console awake until everything is copied. If an upload breaks off, it leaves a damaged file, so keep a copy of what you replace. Don't replace files of the game that is running.

Passwords and files aren't encrypted, so only use the server in a network you trust. It has no TLS, and only passive mode.

Up to 12 connections work at once. FTP programs use one to browse, and one for each file they copy at the same time. "Connections" shows what each of them does, and can end them.

## Settings

- **Turn on with the console:** the server starts by itself, about 30 seconds after the console.
- **Ask for a login:** if you turn this off, everyone in your network can open the shared folder.
- **Password:** "New" makes one with 8 digits. It's saved on the SD card as plain text.
- **Folder:** what FTP programs can open, at first the whole SD card. They can't get to anything outside of it.
- **Read-only:** nobody can upload, change or delete files.
- **Disconnect when idle:** ends connections that do nothing for this long, at first 5 minutes.

If you change the port, the login or the folder, everyone is disconnected.

## If it doesn't work

- **Can't use port 5000:** another plugin probably uses it. Choose a different port.
- **Check settings:** the server didn't start with the console, because one of its settings is invalid. The menu says which one. Correct it in `/config/nx2-imgui-ftp/config.ini` and [restart the plugin](../plugins/README.md). Until then, the plugin doesn't save changes, so that nothing in the file is lost. "Turn on" still works. If the folder is the invalid setting, you have to choose one first.
- **Saved folder missing:** choose another folder. Nothing changes until you do.

For anything else, look at the log, `/logs/nx2-imgui-ftp.log`.

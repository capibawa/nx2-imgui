# FTP Server

This plugin lets you copy files between the SD card and a PC over your network, even while you play.

![Copying files and choosing the folder that FTP programs can open](../../docs/ftp.webp)

To install it and open the menu, see [Installing](../../README.md#installing).

## Copying files

1. Open the menu and press "Turn on".
2. On a PC in the same network, open an FTP program like [FileZilla](https://filezilla-project.org).
3. Enter the address, port, user name and password from the menu.

Keep the console awake until everything is copied. An interrupted upload leaves a damaged file, so keep a copy of what you replace. Don't replace files of the running game.

Passwords and files aren't encrypted, so only use the server in a network you trust. It has no TLS, and only supports passive mode.

Up to 12 connections work at once. FTP programs use one to browse, and one for each file they copy at the same time. "Connections" shows what each of them is doing, and lets you end them.

## Settings

- **Turn on with the console:** the server starts by itself, about 30 seconds after the console.
- **Ask for a login:** if you turn this off, anyone in your network can open the shared folder.
- **Password:** "New" creates one with 8 digits. It's saved on the SD card as plain text.
- **Folder:** what FTP programs can open, by default the whole SD card. They can't get to anything outside it.
- **Read-only:** nobody can upload, change or delete files.
- **Disconnect when idle:** ends connections that do nothing for this long, by default 5 minutes.

Changing the port, the login or the folder disconnects everyone.

## Troubleshooting

- **Can't use port 5000:** another plugin is probably using it. Choose a different port.
- **Check settings:** the server didn't start with the console, because one of its settings is invalid. The menu says which one. Correct it in `/config/nx2-imgui-ftp/config.ini` and [restart the plugin](../plugins/README.md). Until then, the plugin doesn't save changes, so that nothing in the file is lost. "Turn on" still works, but if the folder is the invalid setting, you have to choose one first.
- **Saved folder missing:** choose another folder. Nothing changes until you do.

For anything else, check the log, `/logs/nx2-imgui-ftp.log`.

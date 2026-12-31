# Save Backups

This plugin backs up your save each time you close a game. If a save gets damaged, or you want to go back to an earlier point, you can restore a backup from the menu.

![Choosing a backup of a game and restoring it](../../docs/save-backups.webp)

The backups are on the SD card. In case the card breaks, [copy them to your PC](#copying-backups-to-a-pc) from time to time.

To install it and open the menu, see [Installing](../../README.md#installing).

## Backing up

This happens by itself. Close a game as usual, and a moment later you see "Save backed up" at the top of the screen. If the save is still the same as in one of your backups, there's no new one and no message.

Sleep mode doesn't close a game, so there's no backup until you close it yourself. Do that before you turn the console off too, otherwise the save isn't backed up.

You can also make a backup yourself:

- **Back up all:** this button is on the first page and backs up all your games at once, except the one you're playing and the ones you turned off in the settings. Press it after you install the plugin to have a backup of every game.
- **Back up now:** this one is on a game's page and only backs up that game. Close the game first, because the plugin never opens the save of a running game.

If several people use your console, everyone's saves are backed up. The menu shows who each one belongs to.

## Restoring a backup

1. Close the game.
2. In the menu, choose the game and the backup you want, and press "Restore".
3. Wait until the menu says "Backup restored", then start the game. Don't turn the console off before that. A large save can take a while.

Before your save is replaced, the plugin backs it up, so you can go back if you change your mind. If you already have a backup of that save, it doesn't make a second one, and the menu tells you which backup it is.

If you deleted your save, the plugin has nothing to replace. Start the game once so that it creates a new save, then close it and restore the backup.

A backup always goes back to the user it was made from. You can't use it for someone else, or for a user you added again after a reset or on another console.

Some games have two saves, one for the Switch 1 edition and one for the Switch 2 edition. Their backups are on the same page, and each one says which edition it's from. A backup goes back to that edition unless you choose the other one.

If you start kaiHEN with the save of a game, like Civilization VII, Minecraft, Seedsow Lullaby, SmileBASIC 4, Jinki: Resurrection or Balatro, be careful with backups of that game. One from before you set it up doesn't have what kaiHEN needs, so kaiHEN won't start after you restore it. The menu reminds you of this before it replaces the save.

Also be careful with games you play online. If your save suddenly goes back to an earlier point, the game may take that for cheating.

## Swapped games

SeedSwap, nx2-layered and nx2-flow can start a game in the place of one you have installed. While it's there, its progress is stored in the installed game's save. The plugin reads these tools' files to find out which game a save is from, so the backup is listed under the game you played. The tool has put the installed game's own save away, so you can't back that one up until you switch back.

You can only restore a backup like that while its game is in place. If the menu says that it isn't, or that another game is, switch to yours first.

SeedSwap only swaps the save of the user you chose in its settings. If someone else starts the game, it writes into their save of the installed game instead. So while another game is in place, the plugin doesn't back up or restore the installed game's saves for any user. If someone did start the wrong game that way, switch back and restore their last backup before they play.

If the same game is installed too, you have two saves of it. Their backups are on the same page, and each one says which save it's from. When you restore one, choose which of the two saves it replaces.

Some saves can't be backed up, or end up under the wrong game:

- **Saves on the SD card:** nx2-layered and nx2-flow normally let a game save directly to the SD card, but the plugin only backs up saves that are on the console. To keep these, copy the `nx2` and `nx2-flow` folders from the SD card to your PC.
- **An interrupted switch in SeedSwap:** SeedSwap replaces the save first, and writes down which game it's from after that. If the console turns off in between, the plugin still takes it for the save of the game you had before. Restore that game's last backup from before the switch, then switch again.
- **Other tools:** if another tool swaps the saves, the plugin doesn't notice, and lists the backups under the installed game.

## Keeping backups

The plugin keeps the last 20 backups of each save, and deletes older ones. You can change the number in the settings, or keep all of them.

To keep a backup for good, open it and turn on "Keep this backup". It stays until you delete it yourself, and doesn't count toward the 20.

You can also give it a name there, like "Before final boss", so that it's easier to find in the list. That turns on "Keep this backup" as well.

In the settings, you can also choose which games are backed up, and see how much space the backups use.

## Copying backups to a PC

Copy the folder `/config/nx2-imgui-save-backups/backups`, for example with the [FTP Server](../ftp/README.md). To use the backups again, copy it back to the same place and restart the console.

## Troubleshooting

- **Save not backed up:** something went wrong after you closed the game. The SD card may be full, for example. To find out what happened, open the menu, choose the game and press "Back up now".
- **Can't tell which game has this save:** SeedSwap, nx2-layered or nx2-flow was interrupted while it switched games, so the save could be from either one. The plugin leaves it alone until that's fixed. With nx2-layered or nx2-flow, open the tool again so that it can put the save back. SeedSwap doesn't switch anymore until the interrupted switch is fixed, and its Log tab tells you what happened. After that, try the backup once more.
- **Save incomplete:** a restore was interrupted, for example because the power went out, so only part of the save was replaced. Restore a backup before you start the game. The save you had before is in the list too. If the game has more than one save, the menu tells you which one it is, and it's already chosen when you press "Restore". If you've already played the game with the plugin turned off and your save was fine, you can ignore this. The message goes away once the game has saved again. Until then, the plugin doesn't back up that save.

For anything else, check the log, `/logs/nx2-imgui-save-backups.log`.

## Editing saves

Each game has a folder in `backups`, named after its title ID. It has a folder for each user, and those have one for each backup, with the save in `files`. A game with a save for each edition has two folders. If a game was in another title's place, the name of the user's folder has an `@` in it, followed by the name of its save. If a tool doesn't know the title ID of a game, the game's folder has a made-up one that starts with `01ff`.

You can edit those files and then restore the backup. Also delete the line that starts with `hash` in its `info.ini`. The plugin uses that line to check for damaged backups, and would refuse an edited one.

## Uninstalling

Delete the plugin and restart kaiHEN. Your saves don't change, and the backups stay on the SD card. If you don't need them anymore, also delete `/config/nx2-imgui-save-backups`.

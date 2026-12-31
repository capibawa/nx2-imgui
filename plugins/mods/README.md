# Mods

This plugin turns LayeredFS mods on and off, for Switch and Switch 2 games.

![Turning on mods and saving them as a set](../../docs/mods.webp)

To install it and open the menu, see [Installing](../../README.md#installing).

## Adding mods

1. Start the game and open the menu. It shows the folder for the game's mods, like `/kaihen/contents/0400f2c0115b6000/mods`. If the game already has mods, open "Details" to see the folder. Create it if it isn't there yet.
2. In that folder, create one for the mod, and copy the mod's `romfs` and `exefs` folders into it.
3. Open the menu again and turn the mod on.
4. Close the game, because the plugin can only move the mod's files then. Open the menu to check that the mod is on, and start the game again.

If the mod has a [`mod.ini`](../../docs/game-mods.md#packaging-a-mod), "Details" shows its version, author and summary. Mods can also have `romfs.bin`, `romfs.replace`, `exefs.nsp`, `exefs_patches` and `nro_patches`. kaiHEN's [LayeredFS docs](https://github.com/ouncebrew/kaihen/blob/main/layeredfs/README.md) explain what each of them does.

Two other entries can appear in the list:

- **Other files** are mods that you added without this plugin.
- **Cheat Helper** is the module of the [cheats plugin](../cheats/README.md). Leave it on if you use cheats.

## How it works

kaiHEN loads mods from the game's folder, so the plugin moves a mod's files there when you turn it on, and back into the mod's own folder when you turn it off. It only does that while the game is closed, because the game reopens romfs files for each read.

Code patches (`.ips` files) are copied to `/kaihen/exefs_patches` or `/kaihen/nro_patches` instead.

## Conflicting mods

If two mods have the same file, the game only gets one of them. By default, that's the one from the mod you added first. "Details" shows which one it is, and "Swap" there switches to the other one.

Code patches are different: kaiHEN uses those of all mods that are on.

## Sets

A set turns on a group of mods at once, and turns off all others. To make one, turn on the mods you want, open "Sets" and press "Save what's on now". If you delete a set, its mods stay.

## Updating or deleting mods

Close the game and turn the mod off first. Then replace, rename or delete its folder.

Don't just copy a new version over the old one, because files that the new version no longer has would stay in the game.

## Troubleshooting

- If the game doesn't start anymore, press "Turn all off". "Turn back on" turns the same mods on again.
- Code patches are for one build ID, so they only work with one version of the game. The menu says if a patch is for a different version.
- Don't use [KaiMods](https://github.com/jasdhfafdsf-web/KaiMods) for the same game, because it can delete your mods' files.

## Uninstalling

Close the game, turn off the mods you don't want anymore, and delete the plugin. Mods that are on keep working without it.

# Mods

Turns LayeredFS mods on and off, for Switch and Switch 2 games.

![Two mods enabled, with Details beside each switch and Sets and All off in the footer](../../docs/mods-menu.png)

[Turning on mods and saving them as a set](../../docs/mods.webp) (earlier menu)

To install it and open the menu, see [Installing](../../README.md#installing).

## Adding a mod

1. Start the game and open the menu. It shows the folder for the game's mods, like `/kaihen/contents/0400f2c0115b6000/mods`. Create it if it isn't there yet. If the game has mods already, the folder is in "Details".
2. Make a folder for the mod in there, and copy the mod's `romfs` and `exefs` folders into it.
3. Open the menu again and turn the mod on.
4. Close the game, and open the menu to see if the mod is on. Then start the game again.

Mods can also have `romfs.bin`, `romfs.replace`, `exefs.nsp`, `exefs_patches` and `nro_patches`. kaiHEN's [LayeredFS docs](https://github.com/ouncebrew/kaihen/blob/main/layeredfs/README.md) explain what each of them does.

The list can also have:

- **Other files:** mods that you added without this plugin.
- **Cheat Helper:** the module of the cheats plugin. Leave it on if you use cheats.

## How it works

While a mod is on, its files are in the game's folder, where kaiHEN loads them. While it's off, they are in the mod's own folder. The plugin only moves them while the game is closed, because romfs files are opened again for each read.

Code patches (`.ips` files) are copied to `/kaihen/exefs_patches` or `/kaihen/nro_patches` instead.

## `mod.ini`

"Details" shows the version, author and summary from the `mod.ini` in a mod's folder. The format is the same as in [KaiMods](https://github.com/jasdhfafdsf-web/KaiMods):

```ini
version=1.0
author=Name
summary=What the mod does
```

## Mods that change the same file

If two mods have the same file, only one of them is used, at first that of the mod you added earlier. Open "Details" to see which one that is, and press "Swap" to use the other one's.

Code patches are different: kaiHEN uses those of all mods that are on.

## Sets

A set turns on some mods and turns off all others. Turn on the mods you want, then open "Sets" and save them.

## Updating or deleting a mod

Close the game and turn the mod off first. Then replace, rename or delete its folder.

If you only copy a new version over the old one, files that it no longer has stay in the game.

## If a mod doesn't work

- If the game doesn't start anymore, press "All off". "Turn back on" turns on the same mods again.
- Code patches are for one build ID, so for one version of the game. The menu says if yours is a different one.
- Don't use KaiMods for the same game, because it can delete your mods' files.

## Removing it

Close the game, turn off the mods you don't want anymore, then delete the plugin. Mods that are on keep working without it.

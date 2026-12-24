# Mods

Turns game mods on and off, for Switch and Switch 2 games.

![Turning on mods and playing with one of them](../../docs/mods.webp)

To install it and open the menu, see [Running a plugin](../../README.md#running-a-plugin).

## Adding a mod

1. Start the game and open the menu. It shows the folder for the game's mods, like `/kaihen/contents/0400f2c0115b6000/mods`. Create it if it isn't there yet.
2. Make a folder for the mod in there, and copy the mod's `romfs` and `exefs` folders into it.
3. Open the menu again and turn the mod on.
4. Close the game, and open the menu to see if the mod is on. Then start the game again.

Mods can also have `romfs.bin`, `romfs.replace`, `exefs.nsp`, `exefs_patches` and `nro_patches`. kaiHEN's [LayeredFS docs](https://github.com/ouncebrew/kaihen/blob/main/layeredfs/README.md) explain what each of them does.

The list can also have:

- **Other files:** mods that you added without this plugin.
- **Cheat helper:** the cheats plugin needs it. Leave it on if you use cheats.

## Showing a mod's version and author

"Details" shows the version, author and summary from the `mod.ini` in a mod's folder. The format is the same as in [KaiMods](https://github.com/jasdhfafdsf-web/KaiMods):

```ini
version=1.0
author=Name
summary=What the mod does
```

## Mods that change the same thing

If two mods have the same file, only one of them can use it. Open "Details" to see which one, and press "Swap" to use the other one's.

## Sets

A set turns on some mods and turns off all others. Turn on the mods you want, then open "Sets" and save them.

If the game doesn't start anymore, press "All off". "Turn back on" turns on the same mods again.

## Updating or deleting a mod

To update a mod, copy the new version into its folder and open the menu.

Close the game and turn a mod off before you delete or rename its folder.

## If a mod doesn't work

- Mods with code patches (`.ips` files) only work with one version of the game. The menu says if yours is a different one.
- Don't use KaiMods for the same game, because it can delete your mods' files.

## Removing it

Close the game, turn off the mods you don't want anymore, then delete the plugin. Mods that are on keep working without it.

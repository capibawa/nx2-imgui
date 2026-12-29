# Cheats

With this plugin you can search a Switch 2 game's memory for a value, like your money, and then change or freeze it. It also runs cheat codes. Both only work in Switch 2 games.

![Finding a number and changing it](../../docs/cheats.webp)

To install it and open the menu, see [Installing](../../README.md#installing).

## First time in a game

Plugins can't reach a game's heap, so the search runs in the cheat helper, a small exefs module inside of the game. Each game needs its own:

1. Start the game, open the menu and press "Install".
2. Close the game and start it again.

Don't play online while the helper is in the game. To take it out, close the game and press "Remove helper" in the menu. That removes it from all your games.

## Changing a value

1. Save your game first, because a search can crash it in rare cases. Then open "Memory search".
2. Choose the type. Most games use 32-bit integers or floats.
3. Press "Enter value" and enter the value as it is now.
4. If there are too many results, change the value in the game. Then enter the new one, or filter by "Increased", "Decreased", "Changed" or "Same". Repeat this until you see a list of addresses.
5. Select an address and enter a new value. If nothing changes in the game, try the next address.

"Freeze" holds a value by writing it ten times a second. It goes on until you turn it off or close the game, even if you stop the plugin.

You can change up to 8 values at a time. The addresses are different each time the game starts, so you have to search again then.

## Memory around a value

![Looking at the memory around a value, and changing one next to it](../../docs/cheat-memory.webp)

Games often keep related values next to each other, like your health and its maximum. So once you've found one, select its address and press "View memory" to look for the others.

The page shows 128 bytes, or 64 for 8-bit integers. "Up" and "Down" show the ones before and after. Select a value to change or freeze it. It also counts as one of the 8.

## Cheat codes

![Turning on cheat codes from a file, and searching for one](../../docs/cheat-codes.webp)

The cheat helper also runs cheat codes in [Atmosphère's format](https://github.com/Atmosphere-NX/Atmosphere/blob/master/docs/features/cheats.md). Each file is for one version of a game, and its name is the first 16 digits of that version's build ID.

1. Open the menu in the game and go to "Cheat codes". It shows where the file has to be, `/kaihen/contents/<title id>/cheats/<build id>.txt`.
2. Copy the file with your codes there.
3. Open the menu again and turn on the cheats you want.

They're off again after you close the game. If you use the same ones each time, press "Save" once, and then only "Load" after each start. "Load" turns on the cheats you saved and turns off all others. It leaves out those that have changed in the file since.

If the menu says that it couldn't read your saved selection, "Save" and "Load" don't work until you fix that. You can still turn cheats on and off. The menu shows which file in `/config/nx2-imgui-cheats` has the problem. Correct it, so that each line is 8 hexadecimal digits, and press "Retry". If you'd rather start over, delete the file.

A cheat with its name in `{}` runs while any other one is on. Codes that pause the game or write a log (`FF0`, `FF1` and `FFF`) do nothing.

## Removing it

Before you delete the plugin, close the game and press "Remove helper" in the menu, or the helper stays in your games.

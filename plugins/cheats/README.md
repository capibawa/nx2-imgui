# Cheats

Searches the memory of a Switch 2 game for a value, and edits or freezes it. It also runs cheat codes.

![Memory search with one edited value and its Freeze switch](../../docs/cheats-menu.png)

[Finding a number and changing it](../../docs/cheats.webp) (earlier menu)

To install it and open the menu, see [Installing](../../README.md#installing).

## First time in a game

Plugins can't reach a game's heap, so the search runs in the cheat helper, a small exefs module in the game.

1. Start the game, open the menu and press "Install".
2. Close the game and start it again.

Don't play online while the module is in the game.

## Changing a value

1. Open "Memory search". Save your game, because a search can crash it in rare cases.
2. Choose the type. Most games use 32-bit integers or floats.
3. Press "Enter value" and enter the current value.
4. If there are too many results, change the value in the game. Then enter the new one, or filter by "Increased", "Decreased", "Changed" or "Same". Repeat this until you see a list of addresses.
5. Select an address and enter a new value. If it has no effect, try the next address.

"Freeze" writes the value ten times a second until you close the game, even if you stop the plugin.

You can change up to 8 values at a time. The addresses are different after each start of the game, so you have to search again.

## Memory around a value

![An edited value in blue with the next value highlighted](../../docs/cheat-memory-menu.png)

[Looking at the memory around a value, and changing one next to it](../../docs/cheat-memory.webp) (earlier menu)

Games often keep related values next to each other, like your health and its maximum. To look for them, tap an address and press "View memory".

The page shows 128 bytes, or 64 for 8-bit integers. "Up" and "Down" show the ones before and after. Tap a value to change or freeze it. It also counts as one of the 8.

## Cheat codes

![Cheat codes with Save and Load above the list](../../docs/cheat-codes-menu.png)

[Turning on cheat codes from a file, and searching for one](../../docs/cheat-codes.webp) (earlier menu)

The cheat helper also runs cheat codes in [Atmosphère's format](https://github.com/Atmosphere-NX/Atmosphere/blob/master/docs/features/cheats.md). Each file is for one version of a game, and is named after the first 16 digits of its build ID.

1. Open the menu in the game and go to "Cheat codes". It shows the path of the file, with the game's title ID and build ID.
2. Copy the file to `/kaihen/contents/<title id>/cheats/<build id>.txt`.
3. Open the menu again and turn on the ones you want.

They're off again after you close the game. To get them back, press "Save" once, and "Load" after each start. "Load" turns on the ones you saved and all others off. It leaves out cheats that changed in the file.

A cheat with its name in `{}` runs while any other is on. Codes that pause the game or write a log (`FF0`, `FF1` and `FFF`) do nothing.

## Removing it

Close the game and press "Remove from all games" in the menu, or the modules stay in your games. Then delete the plugin.

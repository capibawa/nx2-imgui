# Cheats

Searches the memory of a Switch 2 game for a value, like your money or health, and changes it.

![Finding a number and changing it](../../docs/cheats.webp)

To install it and open the menu, see [Installing](../../README.md#installing).

## First time in a game

Plugins can't reach a game's heap, so the search runs in the Cheat Helper, a small exefs module in the game.

1. Start the game, open the menu and press "Add to this game".
2. Close the game and start it again.

Don't play online while the module is in the game.

## Changing a value

1. Save your game, because a search can crash it in rare cases.
2. Choose the type. "Whole number" has 4 bytes, and "Decimal number" is a float.
3. Press "Enter the number" and enter the value you see in the game.
4. If there are too many results, change the value in the game, like by spending money. Then enter the new one, or press "Went up" or "Went down". Repeat this until you see a list of addresses.
5. Tap an address and enter the value you want. If nothing happens in the game, try the next one.

"Freeze" writes the value ten times a second until you close the game, even if you stop the plugin.

You can change up to 8 values at a time. The addresses are different after each start of the game, so you have to search again.

## Removing it

Close the game and press "Remove from all games" in the menu, or the modules stay in your games. Then delete the plugin.

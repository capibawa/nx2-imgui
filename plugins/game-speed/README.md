# Game Speed

With this plugin you can slow a game down, speed it up, or pause it and go through it one frame at a time.

![Slowing a game down, pausing it and going through single frames](../../docs/game-speed.webp)

To install it and open the menu, see [Installing](../../README.md#installing). You need kaiHEN 1.0.0 or later.

## First time in a game

A game's speed can only be changed from inside the game. So kaiHEN adds a small module to it when it starts, but only to the games you choose:

1. Start the game, open the menu and turn on "Use in this game".
2. Close the game and start it again.

You only have to do this once for each game. If you turn it off, the game is back at its normal speed right away, and the module is gone after you restart the game. Do both before you play online.

## Changing the speed

The slider goes from 10% to 400%. Many games don't get to 400%, because the console can't draw them that fast. And games with 30 fps or less may not get all the way down to 10%: at 30 fps, many stop getting slower at about 20%.

While the menu is open, you can also press **X**, **R** and **Y** for the buttons below the slider:

- **Pause (X):** stops the game, but the music keeps playing. Press **X** again to go on.
- **Next frame (R):** shows one more frame while the game is paused. If you hold it, the game goes on slowly.
- **Normal (Y):** back to 100%.

The game keeps its speed when you close the menu. Until it's back to normal, you see the speed at the top of the screen, and you can hide that with "Show the speed during the game". After you close the game, it starts at its normal speed again.

You can also go to the HOME menu while the game is paused, and close the game from there. If you go back to the game instead, it's still paused, though some games move on by a few frames first.

## If a game doesn't look smooth

Try turning off "Change the frame rate too". With it, a game with 60 fps only has 30 at half speed. Without it, the game keeps its 60 fps.

This only works in some games. Many others move everything by the same amount in each frame, so they only slow down if there are fewer frames. If the speed doesn't change anymore, turn it on again.

## If it doesn't work

The plugin doesn't work with every game. The menu says what's wrong:

- **Restart the game:** close the game and start it again. You need to do that after you turn the plugin on, and after you update it. If it still says this, the game may have too many mods. It only has space for ten modules, and this plugin and many mods each need one. Turn off a mod and try again.
- **Waiting:** the game is still starting. If it's running and this doesn't go away, the plugin doesn't work with this game.
- **Lite Salt is on:** the two don't work together. Stop [Lite Salt](https://github.com/ppkantorski/Lite-Salt) and restart the game.
- **No access:** look for `attach = 0` in `/kaihen/config/kaihen.ini`. If it's there, remove that line and restart the console. If it isn't, this is a 32-bit game, and the plugin doesn't work with those.

If a game doesn't start anymore, delete its folder in `/config/nx2-imgui-game-speed/games/plugins`. The folder's name is the game's title ID. If you don't know which one it is, delete all of them, and turn the plugin on again in your other games.

For anything else, look at the log, `/logs/nx2-imgui-game-speed.log`.

## Removing it

Delete the plugin and restart kaiHEN. If a game is open, restart it too, and then the module is gone. You can also delete `/config/nx2-imgui-game-speed`.

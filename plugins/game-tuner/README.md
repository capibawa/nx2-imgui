# Game Tuner

With this plugin you can change how a game runs:

- **[Speed](#changing-the-speed):** slow it down, speed it up, or pause it and go through it one frame at a time.
- **[Frame rate](#changing-the-frame-rate):** let it run at 60 or 120 fps, or hold it at 30 or 40.
- **[Patches](#patches-for-single-games):** add changes for games that need more than that.

If you have this plugin under its old name, Game Speed, see [how to switch](#switching-from-game-speed).

![Slowing a game down, going through single frames and choosing a frame rate](../../docs/game-tuner.webp)

To install it and open the menu, see [Installing](../../README.md#installing). You need kaiHEN 1.0.0 or later.

## First time in a game

The speed and frame rate can only be changed from inside the game. So kaiHEN adds a small module to it when it starts, but only to the games you choose:

1. Start the game, open the menu and turn on "Use in this game".
2. Close the game and start it again.

You only have to do this once for each game. If you turn it off, the game is back at its normal speed and frame rate right away, and the module is gone after you restart the game. Do both before you play online.

## Changing the speed

The slider goes from 10% to 400%. Many games don't get to 400%, because the console can't draw them that fast. And games with 30 fps or less may not get all the way down to 10%: at 30 fps, many stop getting slower at about 20%.

While the menu is open, you can also press **X**, **R** and **Y** for the buttons below the slider:

- **Pause (X):** stops the game, but the music keeps playing. Press **X** again to go on.
- **Next frame (R):** shows one more frame while the game is paused. If you hold it, the game goes on slowly.
- **Normal (Y):** back to 100%.

The game keeps its speed when you close the menu. Until it's back to normal, you see the speed at the top of the screen, and you can hide that with "Show the speed during the game". After you close the game, it starts at its normal speed again.

You can also go to the HOME menu while the game is paused, and close the game from there. If you go back to the game instead, it's still paused, though some games move on by a few frames first.

## Changing the frame rate

If a game has 30 fps, you can choose "60 fps" under "Frame rate" and see how it runs. For a game that already has 60, there's "120 fps", which is the most that the console's own screen can show.

What happens next depends on the game. Some keep their speed and look smoother. Others move everything by the same amount in each frame, so with twice the frames, they run twice as fast. If a game gets too fast, go back to "Game's own".

Often the console can't draw that many frames, and you get something in between, like 40 instead of 60. To make that look smoother in handheld, the plugin also asks for a 120 Hz screen, and for VRR in Switch 2 games.

On a TV, games get 60 fps at most, even if you choose "120 fps". For more, the console may have to lower the TV's resolution, and then you'd only see a part of some games.

If nothing changes, the game either has a limit that the plugin can't reach, or the console can't draw it any faster.

You can also hold a game with 60 fps at 30. Those that go by their frames then run at half speed.

If a game can't keep up 60 fps, try "40 fps". It's smoother than 30, and a steady 40 can look better than a frame rate that keeps changing. It only works in handheld, because it needs a 120 Hz screen. On a TV, the game has its own frame rate instead.

The plugin saves the frame rate for each game, so you only have to choose it once. "Normal" doesn't change it.

### Patches for single games

Some games need a few changes to their code before they can run faster, for example because they limit the frame rate themselves. You can add a patch for that. It's a small text file for one version of a game, and it goes into this folder on your SD card:

`/config/nx2-imgui-game-tuner/patches/`

Its name is the first 16 digits of the game's build ID, like `0123456789ABCDEF.txt`. If you add it while the game is running, restart the game.

The game only gets the changes while you've chosen a frame rate that the patch is for. The menu then says "Uses the patch for this game". With any other frame rate, the game has its own code again. On a TV, where games get 60 fps at most, "120 fps" uses the changes for 60, but the menu then says "60 fps at most on a TV" instead. "40 fps" doesn't use any there. If the patch doesn't fit the game, the plugin doesn't change anything, and `/logs/nx2-imgui-game-tuner.log` says why. If the menu says "Can't change the game's code yet", the plugin can't write the changes at the moment, but it keeps trying.

Only use patches from people you trust. A bad one can crash the game or damage its save data.

To write one yourself, list the changes below the frame rate that they're for:

```ini
# Name and version of the game
[120]
1a2b3c = 7100111f 7100211f
```

- The frame rate can be `[30]`, `[40]`, `[60]` or `[120]`, and a file can have several of them.
- Each line has a place in the game's main code file, then the four bytes the game has there, then the ones it gets. All of them are hexadecimal, and the bytes are written as one number, the way a disassembler shows an instruction.
- The game keeps running in the meantime. The changes are made one by one from top to bottom, and taken back from bottom to top, so put those first that the others need.

## If a game doesn't look smooth

Try turning on "Same frame rate at any speed". Without it, a game with 60 fps only has 30 at half speed. With it, the game keeps its 60 fps.

This only works in some games. Many others move everything by the same amount in each frame, so they only slow down if there are fewer frames. If the speed doesn't change anymore, turn it off again.

## If it doesn't work

The plugin doesn't work with every game. The menu says what's wrong:

- **Restart the game:** close the game and start it again. You need to do that after you turn the plugin on, and after you update it. If it still says this, the game may have too many mods. It only has space for ten modules, and this plugin and many mods each need one. Turn off a mod and try again.
- **Waiting:** the game is still starting. If it's running and this doesn't go away, the plugin doesn't work with this game.
- **Delete Game Speed:** the old version of this plugin is still installed. See [how to switch](#switching-from-game-speed).
- **Lite Salt is on:** the two don't work together. Stop [Lite Salt](https://github.com/ppkantorski/Lite-Salt) and restart the game.
- **No access:** look for `attach = 0` in `/kaihen/config/kaihen.ini`. If it's there, remove that line and restart the console. If it isn't, this is a 32-bit game, and the plugin doesn't work with those.

If a game doesn't start anymore, delete its folder in `/config/nx2-imgui-game-tuner/games/plugins`. The folder's name is the game's title ID. If you don't know which one it is, delete all of them, and turn the plugin on again in your other games.

For anything else, look at the log, `/logs/nx2-imgui-game-tuner.log`.

## Switching from Game Speed

That was the name of this plugin in version 0.12.0. The menu can't update it to Game Tuner, so you have to replace it yourself:

1. Delete `nx2-imgui-game-speed` from `/kaihen/plugins`, or the two get in each other's way.
2. Install Game Tuner and restart kaiHEN.
3. Turn on "Use in this game" again in your games.

You can also delete `/config/nx2-imgui-game-speed`.

## Removing it

Delete the plugin and restart kaiHEN. If a game is open, restart it too, and then the module is gone. You can also delete `/config/nx2-imgui-game-tuner`.

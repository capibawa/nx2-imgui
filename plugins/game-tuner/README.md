# Game Tuner

With this plugin you can change how a game runs:

- **[Speed](#changing-the-speed):** slow it down, speed it up, or pause it and go through it one frame at a time.
- **[Frame rate](#changing-the-frame-rate):** let it run at 60 or 120 fps, or hold it at 30 or 40.

Some games only get past 30 or 60 fps with a [patch](#patches-for-single-games), and some run at the wrong speed without one. The menu shows if you have a patch for the game you're playing.

If you have this plugin under its old name, Game Speed, see [how to switch](#switching-from-game-speed).

![Slowing a game down, going through single frames and choosing a frame rate](../../docs/game-tuner.webp)

To install it and open the menu, see [Installing](../../README.md#installing). You need kaiHEN 1.0.0 or later.

## First time in a game

The speed and frame rate can only be changed from inside the game. So kaiHEN adds a small module to it when it starts, but only to the games you choose:

1. Start the game, open the menu and turn on "Use in this game".
2. Close the game and start it again.

You can already choose a frame rate before the restart. The speed has to wait until the game runs again.

You only have to do this once for each game. If you turn it off, the game is back at its normal speed and frame rate right away, and the module is gone after you restart the game. Do both before you play online.

## Changing the speed

The slider goes from 10% to 400%, but not every game gets that far in both directions:

- **Faster:** many games move everything by the same amount in each frame, so they need more frames to get faster. The screen shows at most 120 per second in handheld and 60 on a TV. A game like that with 60 fps gets to 200% in handheld, if the console can draw it that fast, and stays at 100% on a TV. Games that go by the clock can get faster than that.
- **Slower:** games with 30 fps or less may not get all the way down to 10%. At 30 fps, many stop getting slower at about 20%.

While the menu is open, you can also press **X**, **R** and **Y** for the buttons below the slider:

- **Pause (X):** stops the game, but the music keeps playing. Press **X** again to go on.
- **Next frame (R):** shows one more frame while the game is paused. If you hold it, the game goes on slowly.
- **Normal (Y):** back to 100%.

If a game doesn't look smooth when it's slow, try "Same frame rate at any speed". Without it, a game with 60 fps only has 30 at half speed. With it, the game keeps its 60 fps. This only works in games that go by the clock. If the speed doesn't change anymore, turn it off again.

The game keeps its speed when you close the menu. Until it's back to normal, you see the speed at the top of the screen, and you can hide that with "Show the speed during the game". After you close the game, it starts at its normal speed again.

You can also go to the HOME menu while the game is paused, and close the game from there. If you go back to the game instead, it's still paused, though some games move on by a few frames first.

## Changing the frame rate

If a game has 30 fps, tap "60 fps" below "Frame rate" and see how it runs. For a game that already has 60, there's "120 fps", which is the most that the console's own screen can show. The plugin saves your choice for each game, and "Normal" doesn't change it.

What happens next depends on the game:

| What you see | Why, and what you can do |
| --- | --- |
| It looks smoother and keeps its speed | That's how it should be. |
| It stays at 30 or 60 fps | The game may have a limit of its own, and then it needs a [patch](#patches-for-single-games). It can also be that the console can't draw it any faster. |
| It runs too fast or too slowly | The game goes by its frames. Look for a [patch](#patches-for-single-games), or go back to "Game's own". |
| You get something in between, like 40 instead of 60 | The console can't draw that many frames. In handheld, the plugin asks for a 120 Hz screen to make that look smoother, and for VRR in Switch 2 games. |

You can also go lower. If a game can't keep up 60 fps, try "40 fps". It's smoother than 30, and a steady 40 can look better than a frame rate that keeps changing. With "30 fps", a game that has 60 and goes by its frames runs at half speed.

Not every frame rate works everywhere:

- **On a TV,** games get 60 fps at most, even if you choose "120 fps". For more, the console may have to lower the TV's resolution, and then you'd only see a part of some games. "40 fps" needs a 120 Hz screen, so on a TV the game has its own frame rate instead.
- **In games that use Vulkan or OpenGL,** 60 fps is the most as well, and "40 fps" doesn't work. Most games use NVN, Nintendo's own way to draw, and have all frame rates. You don't have to know which one it is, because the menu tells you when you choose 40 or 120.

You can dock the console or take it out while you play. The frame rate changes right away, but a patch takes a few seconds to follow. Until then, the game can run too fast or too slowly.

### Patches for single games

Some games limit the frame rate themselves, or expect that it never changes. They need a few changes to their code first, and you can add those with a patch. It's a small text file for one version of a game, and it goes into this folder on your SD card:

`/config/nx2-imgui-game-tuner/patches/`

Its name is the first 16 digits of the game's build ID, like `0123456789ABCDEF.txt`. You don't have to look that up: choose a frame rate, and the menu shows the name that a patch for your game needs. If you add the file while the game is running, restart the game.

The plugin doesn't come with patches, and it can't tell if a game needs one. A game that is a bit too slow for 60 fps can look the same as one with a limit.

The game only gets the changes while you've chosen a frame rate that the patch is for. With any other one, it has its own code again. Next to "Frame rate", you can see what the plugin does with the patch:

- **No patch:** there's no file for this version of the game.
- **Patch in use:** the game has the changes for this frame rate.
- **Patch for 120 fps:** there is one, but not for the frame rate you chose. On a TV, "120 fps" uses the changes for 60.
- **Patch isn't used yet:** the plugin can't write the changes at the moment, but it keeps trying.
- **Patch failed:** the plugin didn't change anything. The menu says why, and `/logs/nx2-imgui-game-tuner.log` has the details. If the game's code is different, the patch is probably for another version of the game.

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

## If it doesn't work

The plugin doesn't work with every game. The menu says what's wrong:

- **Restart the game:** close the game and start it again. You need to do that after you turn the plugin on, and after you update it. If it still says this, the game may have too many mods. It only has space for ten modules, and this plugin and many mods each need one. Turn off a mod and try again.
- **Waiting:** the game is still starting.
- **Doesn't work:** the plugin has waited for 30 seconds, but can't see the game's frames. It can't change anything in this game then.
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

# FPS

This plugin shows how a game runs while you play: the frame rate and frame times, the CPU and GPU load, temperatures and battery.

![The three layouts of the FPS overlay, and its settings](../../docs/fps.webp)

To install it and open the menu, see [Installing](../../README.md#installing).

In the menu, you can choose the layout, the corner and what it shows:

- **Frame rate stats:** the 1% low, or the slowest and fastest second. Both cover the last 36 seconds.
- **Frame time graph:** slow frames are yellow.
- **CPU load:** each core that the game can use, or all of them together. This needs kaiHEN 1.0.0 or later.
- **Temperature:** the chip, or the board and battery too.
- **Battery:** the icon is green while it charges, and red at 20% or less.

"Reset" restores the default settings.

## Frame rate

To measure the frame rate, something inside the game has to count the frames. The plugin has a small counter for that, which kaiHEN adds to each 64-bit game when the game starts. If a game was already open when you installed the plugin, close it and open it again.

This needs kaiHEN 1.0.0 or later. With an older version, you see the GPU load, temperatures and battery, but usually no frame rate.

You can also use [Lite Salt](https://github.com/ppkantorski/Lite-Salt), for example because another overlay needs it. The plugin then shows the frame rate from Lite Salt, and its own counter does nothing in games that have both.

If a game has problems with the counter, you can leave it out of that game. Create `/config/nx2-imgui-fps/counter/exceptions.txt` with an `X` and the game's title ID, like `X0100000000010000`, and start the game again. Put each game on its own line.

## Troubleshooting

If there's no frame rate, the HUD still shows the rest. The list of plugins says why, and the FPS menu says what to do about it:

- **Waiting:** no frames were counted in the last second, for example because the game is still starting or loading. Homebrew has to count its own frames. If it doesn't, this never goes away.
- **No counter:** nothing has counted a frame in this game yet. If it stays like this, close the game and open it again. If that doesn't help, the counter doesn't work with this game, but [Lite Salt](https://github.com/ppkantorski/Lite-Salt) might.
- **No access:** kaiHEN's attach module isn't in this game. 32-bit games never have it, so they have no frame rate. All 64-bit games have it, unless it's turned off with `attach = 0` in `/kaihen/config/kaihen.ini`. Remove that line and restart the console.

If the menu says that a setting is invalid, correct it in `/config/nx2-imgui-fps/config.ini` and [restart the plugin](../plugins/README.md). Until then, the plugin doesn't save changes, so that nothing in the file is lost.

For anything else, check the log, `/logs/nx2-imgui-fps.log`.

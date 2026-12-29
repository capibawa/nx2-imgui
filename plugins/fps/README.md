# FPS

This plugin shows how a game runs while you play it: the frame rate and frame times, the GPU load, temperatures and battery.

![The three layouts of the FPS overlay, and its settings](../../docs/fps.webp)

To install it and open the menu, see [Installing](../../README.md#installing).

For the frame rate, you also need [Lite Salt](#frame-rate).

In the menu, you can choose the layout, the corner and what it shows:

- **Frame rate stats:** the 1% low, or the slowest and fastest second. Both cover the last 36 seconds.
- **Frame time graph:** slow frames are yellow.
- **CPU load:** this does nothing since kaiHEN 1.0.0, which doesn't measure the load anymore.
- **Temperature:** the chip, or the board and battery too.
- **Battery:** the icon is green while it charges, and red at 20% or less.

"Reset" sets everything back to how it was at first.

## Frame rate

The plugin can only show the frame rate if something in the game counts the frames. kaiHEN [doesn't do that itself anymore](https://github.com/ouncebrew/kaihen/pull/86) since 1.0.0, so you need [Lite Salt](https://github.com/ppkantorski/Lite-Salt):

1. Extract its latest release to the SD card. If there's none yet, [build it from source](https://github.com/ppkantorski/Lite-Salt#building-from-source).
2. Restart the console, because Lite Salt has to be running before a game starts.
3. Start the game. If it was still open, close it first.

Lite Salt doesn't work with every game and mod. [Its notes](https://github.com/ppkantorski/Lite-Salt#good-to-know) say which ones have problems.

It doesn't measure the CPU load either. For everything else in the HUD, you don't need it.

## If it doesn't work

If there's no frame rate, the HUD still shows the rest. The list of plugins says why, and the FPS menu what to do about it:

- **Waiting:** the game didn't draw anything in the last second, for example because it's still starting or loading.
- **No counter:** nothing counts the frames of this game. [Install Lite Salt](#frame-rate), then start the game again.
- **No access:** kaiHEN's attach module isn't in this game. It's in all 64-bit games, unless `/kaihen/config/kaihen.ini` turns it off with `attach = 0`. Remove that line and restart the console.

If the menu says that a setting is invalid, correct it in `/config/nx2-imgui-fps/config.ini` and [restart the plugin](../plugins/README.md). The plugin doesn't save changes until then, so that nothing in the file is lost.

For anything else, look at the log, `/logs/nx2-imgui-fps.log`.

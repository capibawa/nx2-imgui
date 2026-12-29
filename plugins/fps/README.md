# FPS

Shows the frame rate and frame times of a game while you play, with the CPU and GPU load, temperatures and battery.

![The three layouts of the FPS overlay, and its settings](../../docs/fps.webp)

To install it and open the menu, see [Installing](../../README.md#installing).

In the menu, choose the layout, the corner and what it shows:

- **Frame rate stats:** the 1% low, or the slowest and fastest second. Both cover the last 36 seconds.
- **Frame time graph:** slow frames are yellow.
- **CPU load:** each core, or the average of all.
- **Temperature:** the chip, or the board and battery too.
- **Battery:** the icon is green while it charges, and red at 20% or less.

"Reset" sets everything back to how it was at first.

## Frame rate with a newer kaiHEN

Something in the game has to count its frames. kaiHEN did that itself until [a change on December 28, 2026](https://github.com/ouncebrew/kaihen/pull/86). With a newer version, install [Lite Salt](https://github.com/ppkantorski/Lite-Salt):

1. Extract its latest release to the SD card. If there's none yet, [build it from source](https://github.com/ppkantorski/Lite-Salt#building-from-source).
2. Restart the console, so that Lite Salt is running before a game starts.
3. Start the game. If one was open all the time, close it and start it again.

Read [its notes](https://github.com/ppkantorski/Lite-Salt#good-to-know) too, they say which games and mods don't work with it. You don't need it with an older kaiHEN.

Lite Salt doesn't measure the CPU load, so that is only there with an older kaiHEN. Everything else in the HUD works without a counter.

## If it doesn't work

If there's no frame rate, the HUD only shows the rest. The list of plugins says why, and the FPS menu what to do about it:

- **Waiting:** the game didn't draw anything in the last second, for example because it's still starting or loading.
- **No counter:** nothing counts the frames of this game. See above, and start the game again after installing Lite Salt.
- **No access:** kaiHEN's attach module isn't in this game. It has to be on in kaiHEN's settings. An older kaiHEN only adds it to Switch 2 games, a newer one also to 64-bit Switch games.

If the menu says that a setting is invalid, correct it in `/config/nx2-imgui-fps/config.ini` and [restart the plugin](../plugins/README.md). Until then, it doesn't save changes, so that nothing in the file is lost.

For anything else, look at `/logs/nx2-imgui-fps.log`.

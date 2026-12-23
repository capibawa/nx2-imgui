# FPS

Shows the frame rate of a Switch 2 game while you play, and how busy and warm the console is.

![The FPS overlay on top of a game](../../../docs/fps-overlay.webp)

- **FPS:** the frame rate
- **Lows:** the 1% low, which is the average of the slowest 1% of the frames, or the slowest and the fastest second. All of them are about the last 36 seconds
- **Graph:** how long each frame took. Slow ones stick out in yellow
- **CPU:** how busy each core is, or all of them together
- **GPU:** how busy it is
- **Temperature:** of the chip, or of the board and the battery too
- **Battery:** how full it is. The icon is green while it charges

To install it and open the menu, see [Running a plugin](../../../README.md#running-a-plugin).

It shows up when a game is running. In the menu, you can turn each part on or off, and choose the layout, the corner, the size and the background. The layouts are a panel, a bar in one line and a narrow list. Your choices are saved in `/config/nx2-imgui-fps/config.ini`.

If it says "No FPS", kaiHEN is too old or its attach module isn't in the game.

What can't be read is left out, and `/logs/nx2-imgui-fps.log` says why.

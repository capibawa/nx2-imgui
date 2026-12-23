# FPS

Shows the frame rate of a Switch 2 game while you play, with the load, temperature and battery of the console.

![The FPS overlay on top of a game](../../../docs/fps-overlay.webp)

To install it and open the menu, see [Running a plugin](../../../README.md#running-a-plugin).

In the menu, choose the layout and what it shows:

- **Lows:** the average of the slowest 1% of the frames, or the slowest and fastest second. Both cover the last 36 seconds.
- **Graph:** how long each frame took. Slow frames are yellow.
- **CPU load:** each core, or all of them together.
- **Temperature:** the chip, or the board and battery too.
- **Battery:** the icon is green while it charges.

"No FPS" means that kaiHEN is too old, or that its attach module isn't in the game. If anything else is missing, look at `/logs/nx2-imgui-fps.log`.

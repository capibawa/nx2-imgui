# FPS

Shows the frame rate and frame times of a Switch 2 game while you play, with the CPU and GPU load, temperatures and battery.

![FPS settings with the graph turned off](../../docs/fps-menu.png)

[The three layouts of the FPS overlay, and its settings](../../docs/fps.webp) (earlier menu)

To install it and open the menu, see [Installing](../../README.md#installing).

In the menu, choose the layout and what it shows:

- **Lows:** the 1% low, or the slowest and fastest second. Both cover the last 36 seconds.
- **Graph:** the frame times. Slow frames are yellow.
- **CPU load:** each core, or the average of all.
- **Temperature:** the SoC, or the board and battery too.
- **Battery:** the icon is green while it charges.

It needs kaiHEN's attach module, which is only in Switch 2 games. Without it, or if kaiHEN is too old to count frames, it only says "No FPS". If something else is missing, look at `/logs/nx2-imgui-fps.log`.

# FPS

Shows the frame rate and frame times of a Switch 2 game while you play, with the CPU and GPU load, temperatures and battery.

![The three layouts of the FPS overlay, and its settings](../../docs/fps.webp)

To install it and open the menu, see [Installing](../../README.md#installing).

In the menu, choose the layout, the corner and what it shows:

- **Frame rate stats:** the 1% low, or the slowest and fastest second. Both cover the last 36 seconds.
- **Frame time graph:** slow frames are yellow.
- **CPU load:** each core, or the average of all.
- **Temperature:** the chip, or the board and battery too.
- **Battery:** the icon is green while it charges, and red at 20% or less.

"Reset" sets everything back to how it was at first.

## If it doesn't work

"No FPS" means that kaiHEN can't count the frames. It needs kaiHEN's attach module, which is only in Switch 2 games, and a kaiHEN that is [new enough](../../README.md#installing).

If the menu says that a setting is invalid, correct it in `/config/nx2-imgui-fps/config.ini` and [restart the plugin](../plugins/README.md). Until then, it doesn't save changes, so that nothing in the file is lost.

For anything else, look at `/logs/nx2-imgui-fps.log`.

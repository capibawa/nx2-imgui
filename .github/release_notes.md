You can now slow games down, speed them up or pause them, with the new Game Speed plugin. The FPS plugin shows the frame rate without Lite Salt, and the CPU load is back. If you make plugins, they can show images now.

## Updating

If you have 0.10.0 or later, open "Settings" in our menu and then "Updates". When the update is installed, press "Restart plugins" there. If a game is open, close it and start it again, or you won't see its frame rate. In 0.10.0, you find the updates by choosing the version at the bottom of the menu.

This doesn't install Game Speed, because the menu only updates the plugins you already have. Copy `nx2-imgui-game-speed.nso` from the zip to `kaihen/plugins` and restart kaiHEN.

**If you have Lite Salt**, you can remove it if you only installed it for the frame rate. The FPS plugin doesn't need it anymore, and Game Speed doesn't work while it's on. If you keep it for something else, the FPS plugin goes on using its frame rate.

In 0.10.0 and 0.11.0, you can't get to the updates if only one of your plugins has a menu. Then replace all files in `kaihen/plugins` with the ones from the zip, and restart kaiHEN. Your settings and saved codes stay as they are. Do the same if you have a version before 0.10.0, and read [the 0.10.0 notes](https://github.com/capibawa/nx2-imgui/releases/tag/v0.10.0) too.

## What's new

- **Game Speed:** choose a speed from 10% to 400%, or pause the game and go through it one frame at a time. The first time you use it in a game, turn on "Use in this game" and restart the game. Turn it off again before you play online. [Its page](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/plugins/game-speed/README.md) has the rest.
- **Frame rate without Lite Salt:** the FPS plugin has its own frame counter now. kaiHEN adds it to each 64-bit game when you start the game, and that includes games for the first Switch.
- **CPU load:** you can see it again, for each core that the game can use or as an average.
- **Crashes with the cheat helper or the ImGui Demo mod:** some games crashed with one of them installed, and that's fixed. If the cheat helper crashed one of your games, close the game, press "Remove helper" in the cheats menu and install it again. This takes it out of all your games, so install it again in the others too. If nothing crashed, you can leave it as it is. If you use the ImGui Demo mod, replace it with the one from the zip.
- **HOME menu:** if you press HOME and open our menu right away, you now see the HOME menu behind it. Before, it could still be the game.
- **Volume and notifications:** the overlay no longer hides them, or other things that the console shows on top of a game.
- **Plugin Manager:** that's what the "Plugins" menu is called now.

## Limitations

- 32-bit games have no frame rate, and you can't change their speed either. Homebrew only has a frame rate if it counts its own frames.
- The frame counter doesn't work with every game. If the menu still says "No counter" after you've restarted the game, try [Lite Salt](https://github.com/ppkantorski/Lite-Salt). If a game has problems with the counter, you can [leave it out of that game](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/plugins/fps/README.md#frame-rate).
- Game Speed doesn't work with every game. Many games don't get to 400%, because the console can't draw them that fast.

## Download

If you're new here, extract the zip, copy `kaihen` and `switch` to the SD card and restart kaiHEN. You can leave out what you don't need. The [README](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/README.md#installing) says what each file does.

- You need [kaiHEN 1.0.0](https://github.com/ouncebrew/kaihen/releases/latest) or later.
- Ultrahand and our menu don't work together, so remove Ultrahand first. If you only want the demo app or game mods, you can keep it.

## For developers

- **Images in plugins:** `Overlay_CreateImage` turns pixels into an image for `ImGui::Image`, and `Overlay_DestroyImage` removes it again. [The guide](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/docs/plugins.md#images) says how large images can be, and the [image example](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/examples/plugin/image/main.cpp) shows a PNG file.
- **Your users need 0.12.0 too:** plugins that you build with this version don't work with an older `nx2-imgui.nso`. Plugins that are already built still work.
- **Code in games:** if a plugin needs more of a game than it can reach from outside, the guide now shows [how to put a module in the game and control it](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/docs/plugins.md#code-in-the-game). Game Speed works like that. It was an example mod before, and the plugin replaces that.
- **Functions in game mods:** `Links_Find` and `Links_Replace` now also work with modules whose code can't be read. If you only know a part of a function's name, `Links_FindName` gives you the full one.
- **Crash in game mods:** if your mod uses `src/startup/` from nx2-imgui, copy that folder again and rebuild the mod to get the fix from above.

To update your own project, delete `include/nx2-imgui/`, `src/common/`, and `src/plugin/` or `src/mod/`, and copy them again.

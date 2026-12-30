You can now slow games down, speed them up or pause them, with the new Game Speed plugin. The FPS plugin shows the frame rate without Lite Salt, and the CPU load is back.

## Updating

If you have 0.10.0 or later, open "Settings" in the menu and then "Updates". When the update is installed, press "Restart plugins" there. If a game is open, close it and start it again, or you won't see its frame rate. In 0.10.0, you find the updates by choosing the version at the bottom of the menu.

In 0.10.0 and 0.11.0, you can't get to the updates if only one of your plugins has a menu. Then replace all files in `kaihen/plugins` with the ones from the zip, and restart kaiHEN. Your settings and saved codes stay as they are. Do the same if you have a version before 0.10.0, and read [the 0.10.0 notes](https://github.com/capibawa/nx2-imgui/releases/tag/v0.10.0) too.

**To get Game Speed**, copy `nx2-imgui-game-speed.nso` from the zip to `kaihen/plugins` and restart kaiHEN. The menu only updates the plugins you already have.

**If you only installed Lite Salt for the frame rate**, you can remove it. The FPS plugin doesn't need it anymore, and Game Speed doesn't work while it's on.

## What's new

- **Game Speed:** choose a speed from 10% to 400%, or pause the game and go through it one frame at a time. The first time you use it in a game, turn on "Use in this game" and restart the game. Turn it off again before you play online. [Its page](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/plugins/game-speed/README.md) has the rest.
- **Frame rate without Lite Salt:** the FPS plugin has its own frame counter now. It's for 64-bit games, and that includes games for the first Switch.
- **CPU load:** you can see it again, for each core that the game can use or as an average.
- **Smoother games:** a large menu could take frames from the game while it was open. Now the game goes first.
- **Volume and notifications:** the overlay no longer hides them, or other things that the console shows on top of a game.
- **Crashes with the cheat helper or the ImGui Demo mod:** some games crashed with one of them installed, and that's fixed. If that happened to you with the cheat helper, close the game, press "Remove helper" in the cheats menu and install it again. This takes it out of all your games, so install it again in the others too. If you use the ImGui Demo mod, replace it with the one from the zip.

## Limitations

- 32-bit games have no frame rate, and you can't change their speed either.
- The frame counter and Game Speed don't work with every game. If the FPS menu still says "No counter" after you've restarted the game, try [Lite Salt](https://github.com/ppkantorski/Lite-Salt). If a game has problems with the counter, you can [leave it out of that game](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/plugins/fps/README.md#frame-rate).

## Download

If you're new here, extract the zip, copy `kaihen` and `switch` to the SD card and restart kaiHEN. You can leave out what you don't need. The [README](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/README.md#installing) says what each file does.

- You need [kaiHEN 1.0.0](https://github.com/ouncebrew/kaihen/releases/latest) or later.
- Ultrahand doesn't work together with this menu, so remove it first. If you only want the demo app or game mods, you can keep it.

## For developers

- **Images in plugins:** `Overlay_CreateImage` turns pixels into an image for `ImGui::Image`. [The guide](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/docs/plugins.md#images) has the details, and the [image example](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/examples/plugin/image/main.cpp) shows a PNG file.
- **Code in games:** if a plugin needs more of a game than it can reach from outside, it can put a module in the game, like Game Speed does. [The guide](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/docs/plugins.md#code-in-the-game) now shows how.
- **Your users need 0.12.0 too:** plugins that you build with this version don't work with an older `nx2-imgui.nso`. Plugins that are already built still work.

To update your own project, delete `include/nx2-imgui/`, `src/common/`, and `src/plugin/` or `src/mod/`, and copy them again. If your game mod uses `src/startup/`, copy that too and rebuild the mod, because it has the fix for the crashes.

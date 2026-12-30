The FPS plugin now shows the frame rate without Lite Salt, and the CPU load is back. If you make plugins, they can show images now.

**If you have 0.10.0 or later, you can update in the menu.** Open "Settings" and then "Updates". In 0.10.0, choose the version at the bottom of the menu instead. If a game is open, close it and start it again afterwards, or you won't see its frame rate.

In 0.10.0 and 0.11.0, you can't get to the updates if only one of your plugins has a menu. In that case, replace all files in `kaihen/plugins` with the ones from the zip and restart kaiHEN. Your settings and saved codes stay as they are.

If you have an older version, replace all files too, and read [the 0.10.0 notes](https://github.com/capibawa/nx2-imgui/releases/tag/v0.10.0).

## What's new

- **Frame rate without Lite Salt:** the FPS plugin has its own frame counter now, and kaiHEN adds it to each 64-bit game when the game starts. This also works in 64-bit Switch games. If you only installed Lite Salt for the frame rate, you can remove it. If you keep it, the plugin shows the frame rate from Lite Salt, and its own counter does nothing.
- **CPU load:** you can see it again, for each core that the game can use or as an average.
- **Cheat helper and mods:** they could crash games that look up their own modules, and that's fixed. If a game crashed with the cheat helper, close it, press "Remove helper" in the cheats menu and install the helper again. "Remove helper" takes it out of all your games. If no game crashed, you can leave it as it is. If you use the ImGui Demo mod, replace it with the one from the zip.

## Limitations

- 32-bit games have no frame rate. Homebrew only has one if it counts its own frames.
- The new counter doesn't work with every game. If the menu still says "No counter" after you've restarted the game, try [Lite Salt](https://github.com/ppkantorski/Lite-Salt).
- If a game has problems with the counter, you can [leave it out of that game](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/plugins/fps/README.md#frame-rate).

## Download

Extract the zip, copy `kaihen` and `switch` to the SD card and restart kaiHEN. You can leave out what you don't need. The [README](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/README.md#installing) says what each file does.

- You need [kaiHEN 1.0.0](https://github.com/ouncebrew/kaihen/releases/latest) or later.
- If you have Ultrahand, remove it first. You can keep it if you only want the app or game mods.

## For developers

- **Images in plugins:** `Overlay_CreateImage` turns pixels into an image for `ImGui::Image`, and `Overlay_DestroyImage` removes it again. [The guide](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/docs/plugins.md#images) says how large images can be, and the [image example](https://github.com/capibawa/nx2-imgui/blob/v0.12.0/examples/plugin/image/main.cpp) shows a PNG file.
- **Your users need 0.12.0 too:** plugins that you build with this version don't work with an older `nx2-imgui.nso`. Plugins that are already built still work.
- **Functions in game mods:** `Links_Find` and `Links_Replace` now also work with modules whose code can't be read. If you only know a part of a function's name, `Links_FindName` gives you the full one.
- **Crash in game mods:** if your mod uses `src/startup/` from nx2-imgui, copy that folder again and rebuild the mod to get the fix from above.

To update your own project, delete `include/nx2-imgui/`, `src/common/`, and `src/plugin/` or `src/mod/`, and copy them again.

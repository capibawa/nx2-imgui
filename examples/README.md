# Examples

Small programs to learn from and to copy code from. [`make`](../README.md#building) builds all of them, and they aren't in the releases, except for the demo.

If you copy an example that uses [`setting_rows.h`](../src/common/setting_rows.h), copy that header too and adjust its include path.

- [Apps](#apps) for hbmenu
- [Plugins](#plugins) for kaiHEN, which draw on top of games
- [Game mods](#game-mods), which run inside of a game

The Dear ImGui demo exists as all three: [an app](app/demo/main.cpp), and [a plugin](plugin/demo/README.md) that is also a game mod.

## Apps

[ImGui in an app](../docs/apps.md) explains how to make your own.

### [Image](app/image/main.cpp)

Shows a PNG file, with sharp or smooth pixels.

![Zooming a duck and turning Smooth on and off](../docs/examples/image.webp)

### [Input](app/input/main.cpp)

Reads the sticks, buttons, motion, touch and mouse, and shares them with ImGui.

![Moving a ball with the stick and with a finger](../docs/examples/input.webp)

### [Scene](app/scene/main.cpp)

Draws a 3D cube below the windows, with its own shaders.

![Changing the color and size of a turning cube](../docs/examples/scene.webp)

### [Sound](app/sound/main.cpp)

Plays WAV files with the console's audio renderer. [`wav.h`](app/sound/wav.h) and [`player.h`](app/sound/player.h) are there to copy.

![Playing a sound, jumping to another part and turning it down](../docs/examples/sound.webp)

### [Folder Sizes](app/folder-sizes/main.cpp)

Adds up the files of each folder in a thread, with progress and a cancel button.

![Counting the files on the SD card](../docs/examples/folder-sizes.webp)

### [File Picker](app/file-picker/main.cpp)

A dialog to choose a file, in [one header](app/file-picker/file_picker.h) to copy.

![Choosing a text file in a folder](../docs/examples/file-picker.webp)

### [Text Editor](app/text-editor/main.cpp)

Changes text files line by line with the console's keyboard. [One header](app/text-editor/text_file.h) to copy saves them without losing the old file if the console is turned off.

![Changing a line of a settings file, adding another one and saving it](../docs/examples/text-editor.webp)

### [Download](app/download/main.cpp)

Gets a picture or a text from the internet, over HTTPS.

![Downloading a picture](../docs/examples/download.webp)

## Plugins

[ImGui in a plugin](../docs/plugins.md) explains how to make your own.

### [Clock](plugin/clock/main.cpp)

Shows the time during games, in a corner that you choose, and saves that setting.

![Moving the clock to another corner](../docs/examples/clock.webp)

### [Controller Display](plugin/controller-display/main.cpp)

Shows which buttons and sticks are in use.

![Buttons and sticks lighting up during a game](../docs/examples/controller-display.webp)

### [Game Info](plugin/game-info/main.cpp)

Shows the IDs and modules of the running game, and reads its memory.

![Watching a number in the game's memory](../docs/examples/game-info.webp)

### [Stopwatch](plugin/stopwatch/main.cpp)

L + R + d-pad down starts, stops and clears it, also during a game. The controller in the clip is Controller Display.

![Stopping, clearing and starting the time with the buttons](../docs/examples/stopwatch.webp)

## Game mods

[ImGui inside of a game](../docs/game-mods.md) explains how to make your own.

### [Game Speed](mod/game-speed/main.cpp)

Slows a game down, speeds it up or pauses it, by replacing the SDK's and NVN's clocks. Many games move by a fixed step in each frame, so the frame rate changes too: 50% of a game with 60 fps has 30, and it only gets as fast as the console can draw it. That can be turned off for games that go by the clock. Pause keeps the game from making another frame, except for a few with each button press in the menu. Its music goes on.

![A moving floor that gets slower, stops and gets faster](../docs/examples/game-speed.webp)

### [Function Calls](mod/function-calls/main.cpp)

Counts how often the game calls a function, and finds what calls it.

![Adding the callers of a function](../docs/examples/function-calls.webp)

### [Textures](mod/textures/main.cpp)

Lists the game's textures, and can keep one on screen.

![Going through the textures](../docs/examples/textures.webp)

### [Vignette](mod/vignette/main.cpp)

Darkens the edges of the game's picture with its own shaders.

![Making the edges darker](../docs/examples/vignette.webp)

### [Memory Viewer](mod/memory-viewer/main.cpp)

Opens the memory viewer at a struct of the mod.

![Changing a number in the memory](../docs/examples/memory-viewer.webp)

### [Live Values](mod/live-values/main.cpp)

Shows and changes values in the game's memory, by their offset from `main`.

![Changing a value while another one counts up](../docs/examples/live-values.webp)

### [Log](mod/log/main.cpp)

Logs how long the game takes to open its files, and shows the log in a window.

![Filtering the log](../docs/examples/log.webp)

### [Notes](mod/notes/main.cpp)

Keeps notes for each game on the SD card, and shows them during the game.

![Adding a note](../docs/examples/notes.webp)

### [Frame Times](mod/frame-times/main.cpp)

Draws a graph of how long each frame takes.

![The graph during a game with a few slow frames](../docs/examples/frame-times.webp)

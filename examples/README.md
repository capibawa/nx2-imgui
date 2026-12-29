# Examples

These are small programs that you can learn from and copy code from. Only the demo is in our releases, so build the others with [`make`](../README.md#building). They use the overlay's [theme and controls](../docs/theme.md).

- [Apps](#apps) for hbmenu
- [Plugins](#plugins) for kaiHEN, which draw on top of games
- [Game mods](#game-mods), which run inside of a game

The Dear ImGui demo is there as [an app](app/demo/main.cpp), [a plugin](plugin/demo/README.md) and a game mod. The last two are built from the same code.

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

Plays WAV files with the console's audio renderer. For sound in your own app, copy [`wav.h`](app/sound/wav.h) and [`player.h`](app/sound/player.h).

![Playing a sound, jumping to another part and turning it down](../docs/examples/sound.webp)

### [Folder Sizes](app/folder-sizes/main.cpp)

Adds up the files of each folder in a thread, with progress and a cancel button.

![Counting the files on the SD card](../docs/examples/folder-sizes.webp)

### [File Picker](app/file-picker/main.cpp)

Shows a dialog to choose a file. It's all in [one header](app/file-picker/file_picker.h) that you can copy.

![Choosing a text file in a folder](../docs/examples/file-picker.webp)

### [Text Editor](app/text-editor/main.cpp)

Changes text files line by line with the console's keyboard. If the console is turned off while it saves, the old file isn't lost. The code for that is in [one header](app/text-editor/text_file.h) that you can copy.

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

### [Image](plugin/image/main.cpp)

Shows a PNG file in its menu, in different sizes and also see-through.

### [Stopwatch](plugin/stopwatch/main.cpp)

Starts, stops and clears the time when you press L + R + d-pad down, also during a game. The controller you see in the clip is the Controller Display example.

![Stopping, clearing and starting the time with the buttons](../docs/examples/stopwatch.webp)

## Game mods

[ImGui inside of a game](../docs/game-mods.md) explains how to make your own.

### [Game Speed](mod/game-speed/main.cpp)

Slows a game down, speeds it up or pauses it, by replacing the SDK's and NVN's clocks.

Many games move by a fixed step in each frame, so the frame rate has to change too. At 50%, a game with 60 fps has 30, and it can only get as fast as the console can draw it. For games that go by the clock, you can turn off "Change the frame rate too".

Pause stops the game from making new frames. It only makes a few each time you press a button in the menu. Its music goes on.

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

Opens our [memory viewer](../docs/game-mods.md#memory-viewer) at one of the mod's own structs.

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

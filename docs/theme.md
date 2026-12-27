# Using the overlay theme

Include [`nx2-imgui/theme.h`](../include/nx2-imgui/theme.h) in your plugin, mod or app. If you copy the header, keep the [`theme/` directory](../include/nx2-imgui/theme) beside it. The controls are header-only.

## A settings window

Keep your values between frames. Create the rows inside the window each frame, starting where you want the first row.

```cpp
#include "nx2-imgui/theme.h"

bool DrawSettings(bool& shown, int& layout, int& opacity)
{
    static constexpr const char* layouts[] = { "Panel", "Bar", "Compact" };
    bool changed = false;
    Theme::Push();
    if (Theme::BeginWindow("FPS"))
    {
        Theme::Settings rows(480);
        changed |= rows.Switch("Show FPS", &shown);
        changed |= rows.Choice("Layout", &layout, layouts);
        changed |= rows.Slider("Background", &opacity, 0, 100, "%d%%");
    }
    ImGui::End();
    Theme::Pop();
    return changed;
}
```

Each control returns true on the frame its value changes. Selecting the current option returns false. Use `|=` to draw every row even when an earlier one changed. Always pair `Theme::BeginWindow` with `ImGui::End`, even when it returns false.

- `Settings(480)` gives the whole row 480 units of width. Switches and choices respond to a tap anywhere on the row. Sliders respond on the track so a tap on the name leaves the value alone.
- `Choice` takes a zero-based index into a nonempty array. For a list built at runtime, pass the count and a function that returns the name for each index, as in [Cheats](../plugins/cheats/main.cpp). Keep the index in range when loading settings or changing the list.
- `Slider` accepts an `int` or `float`. Match the format to the value, for example `"%d%%"` or `"%.2f"`. For steps with special names like "Never", an integer row also accepts a function that formats the value. It runs for every step in each frame to make room for the longest text, so keep the range small. A row that is too narrow for the name and the number gets a shorter track. See [FTP](../plugins/ftp/main.cpp).
- `Link` returns true when pressed. Use `EmptyLink` when the destination is unavailable. See [FPS](../plugins/fps/main.cpp) and [FTP](../plugins/ftp/main.cpp) for complete menus.

## Text input and custom controls

Use `Field` for one input. The row supplies the hidden ImGui ID and sets the input width. Pass that ID to the input so tapping the label focuses the right field. Return whether the edit changed the value.

```cpp
bool DrawName(Theme::Settings& rows, char* name, size_t capacity)
{
    return rows.Field("Name", 260, [&](const char* id)
    {
        return ImGui::InputText(id, name, capacity);
    });
}
```

Use `rows.Controls(name, width, draw)` for several buttons on one row. The callback draws the group in the space on the right and handles each press separately. Use `ImGui::PushID` and `ImGui::PopID` around repeated labels.

## Toolbars and lists

Use `Theme::Switch("Alpha", &alpha)` in a toolbar. `Theme::Choice` and `Theme::Slider` accept the same array and numeric formats as the rows and respect `ImGui::SetNextItemWidth`. Use a label starting with `##` to hide the name. See [Textures](../examples/mod/textures/main.cpp) and [Live values](../examples/mod/live-values/main.cpp).

Use `Theme::ShortcutButton("Add", 110, ImGuiKey_GamepadFaceUp)` for a button that a controller can press from anywhere in the window, here with X. It shows the icon of that key. `Theme::MainShortcutButton` is the blue version. Pass `ImGuiInputFlags_Repeat` to repeat while the key is held. See [Text editor](../examples/app/text-editor/main.cpp).

If a switch can fail to save, use `Theme::TableSwitch(id, width, value, press)` for a column without names or `Theme::SwitchWithHint(name, hint, width, value, press)`. Pass the stored boolean or integer flag by reference. The callback updates it on success, and the switch draws the resulting state. See [Plugins](../plugins/plugins/main.cpp).

Use `Theme::BeginRowList` and `Theme::EndList` for a scrolling section. Pass the width of the rows, and the list gets wider when it needs a scrollbar. `Theme::BeginList` takes the outer width instead, for a list that has to keep it. Use `Theme::ListButton` for buttons in its rows, so that a finger can scroll the list from there without pressing one. Draw `Theme::Footer` last, outside the list, to keep actions in view. See [Mods](../plugins/mods/main.cpp).

The global names from v0.10.0 remain available. Use `Theme::` for new code. Helpers in `Theme::Detail` are internal.

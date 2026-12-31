# Overlay theme and controls

With [`nx2-imgui/theme.h`](../include/nx2-imgui/theme.h), your windows look and work like the menus of our own plugins. You can use it in plugins, game mods and apps. It's header-only. If you copy it, keep the [`theme/`](../include/nx2-imgui/theme) directory beside it.

Everything is in the namespace `Theme` and works like Dear ImGui. You call it in each frame, and controls return true when they were pressed or changed. Labels work the same too, so `##` hides the rest of one. You can mix all of it with ImGui's own functions.

- [A first menu](#a-first-menu)
- [Settings](#settings)
- [Buttons](#buttons)
- [Controls outside of rows](#controls-outside-of-rows)
- [Lists](#lists)
- [Tables](#tables)
- [Scrolling](#scrolling)
- [Pages](#pages)
- [Dialogs](#dialogs)
- [Text, colors and sizes](#text-colors-and-sizes)
- [Your own controls](#your-own-controls)
- [On screen during a game](#on-screen-during-a-game)
- [Names from v0.10.0](#names-from-v0100)

## A first menu

![A window with a switch, a choice and a slider](theme/first-menu.png)

This is a complete plugin. [ImGui in a plugin](plugins.md) says how to build it.

```cpp
#include "imgui.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"

static bool g_IsShown = true;
static int  g_Layout, g_Opacity = 60;

static void DrawMenu()
{
    static constexpr const char* layouts[] = { "Panel", "Bar", "Compact" };
    if (Theme::BeginWindow("My plugin"))
    {
        Theme::Settings rows(480);
        rows.Switch("Show on screen", &g_IsShown);
        rows.Choice("Layout", &g_Layout, layouts);
        rows.Slider("Background", &g_Opacity, 0, 100, "%d%%");
    }
    Theme::EndWindow();
}

int main()
{
    OverlayInfo info = {};
    info.Name = "my-plugin";
    info.OnDrawMenu = DrawMenu;
    return Overlay_Run(info);
}
```

- `BeginWindow` takes the parameters of `ImGui::Begin`. Call `EndWindow` even if it returns false.
- The window is as large as its contents. If you want another size, call `ImGui::SetNextWindowSize` before it.
- `480` is the width of the rows, without the window's padding. The screen is 1280 x 720.

If you open a window with `ImGui::Begin` instead, call `Theme::Push` before it, and `Theme::Pop` after `ImGui::End`.

## Settings

![One row of each kind, the switch with a hint below its name](theme/settings.png)

`Theme::Settings` draws rows from the current position down. You can tap anywhere on a row, except for a slider, where only the track changes the value.

| Row | Use it for |
|---|---|
| `Switch(name, &value, hint)` | On or off. The hint is optional, a smaller text below the name. |
| `Choice(name, &index, names)` | One of several. |
| `Slider(name, &value, min, max, format)` | An `int` or a `float`. |
| `Field(name, width, draw)` | One input of ImGui, such as `InputText`. |
| `Controls(name, width, draw)` | Several controls in one row. |
| `Link(name, value, color)` | Opening a [page](#pages). The value is optional. With a color, it has a dot too, for a page where there is something to do. |
| `Text(name, value)` | Showing something that can't be changed. |

```cpp
static bool  g_IsLogOn;
static int   g_Corner = 1, g_IdleMinutes;
static float g_Scale = 1;
static char  g_Label[32] = "FPS";

static void DrawSettings()
{
    static constexpr const char* corners[] = { "Top left", "Top right", "Bottom left", "Bottom right" };
    Theme::Settings rows(480);
    rows.Switch("Write a log", &g_IsLogOn, "To /logs/my-plugin.log");
    rows.Choice("Corner", &g_Corner, corners);
    rows.Slider("Scale", &g_Scale, 0.5f, 2, "%.2f");
    rows.Slider("Hide when idle", &g_IdleMinutes, 0, 10, [](int i) { return i == 0 ? "Never" : std::to_string(i) + " min"; });
    rows.Field("Label", 200, [](const char* id) { return ImGui::InputText(id, g_Label, sizeof(g_Label)); });
    rows.Controls("Position", 172, []
    {
        if (Theme::Button("Reset", ImVec2(80, 0)))
            g_Corner = 1;
        ImGui::SameLine();
        if (Theme::Button("Next", ImVec2(80, 0)))
            g_Corner = (g_Corner + 1) % 4;
    });
    rows.Text("Version", "1.0.0");
}
```

- `Choice` needs an index that is in range, also right after you loaded it from a file.
- If you only know the names of a `Choice` at runtime, pass their number and a function: `rows.Choice("Profile", &index, count, [&](int i) { return profiles[i].Name; })`. It can return a `const char*` or a `std::string`.
- After that function, you can pass a hint, like for `Switch`. It can start with the icons of buttons: `{ { ImGuiKey_GamepadL2, ImGuiKey_GamepadR2 }, "opens it" }`.
- `Slider` can also take a function instead of the format, like "Hide when idle" does. It's called for each step in each frame, so only use it for small ranges.
- `Field` passes the ID that the input has to use, and returns what your function returns.
- `Controls` needs the width of all its controls together, with a `Theme::Gap` between two of them.

After each row, its control is ImGui's last item, so functions like `ImGui::IsItemFocused` work.

### Saving

While a finger moves a slider, its value changes in each frame. To write the file only once, wait until nothing is held:

```cpp
static bool g_HasChanged;

static void Save()
{
    if (!g_HasChanged)
        return;
    g_HasChanged = false;
    char text[64];
    snprintf(text, sizeof(text), "shown = %d\nopacity = %d\n", g_IsShown, g_Opacity);
    Overlay_SaveSettings(text);
}

static void DrawAndSave()
{
    Theme::Settings rows(480);
    g_HasChanged |= rows.Switch("Show on screen", &g_IsShown);
    g_HasChanged |= rows.Slider("Background", &g_Opacity, 0, 100, "%d%%");
    if (!ImGui::IsAnyItemActive())
        Save();
}
```

Use `|=` and not `||`, which would skip the rows after one that changed. Set `Save` as `OnCloseMenu` too, because the menu can close while something is held.

Load the settings in `OnStart`, or in a mod after `Overlay_Run`. Check the values from the file before you use them. The [clock](../examples/plugin/clock/main.cpp) does that, and shows an error if its setting can't be loaded or saved.

With a controller, a slider can stay active for a long time. That's why [FPS](../plugins/fps/main.cpp) and [FTP](../plugins/ftp/main.cpp) also save half a second after the last change, even if the slider is still active.

### Changes that can fail

If a change can fail, pass a switch the state itself instead of a pointer. It then only returns that it was pressed, and shows the new state once there is one. This also works for flags.

```cpp
static void DrawBootSwitch(bool starts_at_boot, bool (*set_boot)(bool))
{
    static bool has_failed;
    if (Theme::Settings(480).Switch("Start with the console", starts_at_boot))
        has_failed = !set_boot(!starts_at_boot);
    if (has_failed)
        Theme::TextWrapped(Theme::ErrorColor, 480, "Can't change startup settings. See /logs/my-plugin.log");
}
```

## Buttons

![A gray, a blue and a red button](theme/buttons.png)

| Button | Use it for |
|---|---|
| `Button(label, size)` | Most actions. |
| `MainButton(label, size)` | The action people most likely want. At most one in a window. |
| `DangerButton(label, size)` | Actions that can lose something. |
| `ConfirmButton(label, size)` | Only what deletes something, without a dialog. The first press only asks "Are you sure?", or "Sure?" if the button is too small for that. The second one returns true. Moving away cancels it. |
| `ShortcutButton(label, key, size, flags)` | An action that a button of the controller does too, from anywhere in the window. |
| `MainShortcutButton(label, key, size, flags)` | The blue version of that. |
| `BackButton(label, size)` | Going back, with B too. |
| `IconButton(label, key, size)` | Showing the icon of a key that you read yourself. |

```cpp
static void DrawButtons(int* count)
{
    if (Theme::MainButton("Start"))
        *count = 1;
    ImGui::SameLine();
    if (Theme::Button("Pause"))
        *count = 0;
    ImGui::SameLine();
    if (Theme::DangerButton("Delete all"))
        *count = -1;
}

static void DrawShortcuts(int* count)
{
    if (Theme::ShortcutButton("Add", ImGuiKey_GamepadFaceUp, ImVec2(110, 0), ImGuiInputFlags_Repeat))
        ++*count;
    ImGui::SameLine();
    if (Theme::MainShortcutButton("Save", ImGuiKey_GamepadStart, ImVec2(110, 0)))
        *count = 0;
}
```

- The size works like that of `ImGui::Button`. 0 fits the text, and a negative one goes up to that distance from the right side.
- `ShortcutButton` sets the shortcut and shows the icon of the key. With `ImGuiInputFlags_Repeat`, it repeats while the key is held.
- ImGui names the buttons by their place: `ImGuiKey_GamepadFaceRight` is A, `FaceDown` is B, `FaceUp` is X and `FaceLeft` is Y. A already presses the selected button, and B goes back with a `BackButton`, so they need no shortcuts.
- If you want B to go back without a button for it, use `Theme::IsBackPressed()` between `BeginWindow` and `EndWindow`. It's false if B only closed a list or let go of a slider.
- `IsBackPressed()` is true for every call in the same frame. If B just closed a page, don't ask again for the page below it until the next frame, or both close.
- `Theme::KeyHint({ key, ... }, text)` shows keys in a line of text, and what they do. If there are several, it puts a + between them. The [stopwatch](../examples/plugin/stopwatch/main.cpp) has one.
- If the label of a button changes, end each version with the same `###`, like `"Start###run"` and `"Stop###run"`. Otherwise the button loses the highlight.
- A finger can scroll the window or list from a button without pressing it.

## Controls outside of rows

![A switch, a choice and a slider in one line](theme/toolbar.png)

For a toolbar or a table, you can use `Switch`, `Choice` and `Slider` without a row. `Checkbox` is for tables of small options.

```cpp
static void DrawToolbar(bool* is_on, int* mode, float* speed)
{
    static constexpr const char* modes[] = { "Fast", "Exact" };
    Theme::Switch("Alpha", is_on);
    ImGui::SameLine(0, 2 * Theme::Gap);
    ImGui::SetNextItemWidth(130);
    Theme::Choice("##mode", mode, modes);
    ImGui::SameLine(0, 2 * Theme::Gap);
    ImGui::SetNextItemWidth(160);
    Theme::Slider("Speed", speed, 0, 2, "%.1f");
}
```

- `ImGui::SetNextItemWidth` sets the width of a choice or a slider. The number and the label of a slider are next to that. A label that starts with `##` isn't shown.
- In a table, pass a switch the width of its column: `Theme::Switch("##boot", &value, 120)`. It's in the middle of the column then, and you can tap anywhere in it.

[Textures](../examples/mod/textures/main.cpp) and [Live values](../examples/mod/live-values/main.cpp) use them like this.

### Progress

![A bar with its text next to it, and one with its text inside](theme/progress.png)

`Theme::Progress` shows how much is done, from 0 to 1. If you don't know that yet, use `Theme::IndeterminateProgress`, where a part of the bar moves back and forth. Both can show a text, either inside the bar or next to it. A bar with text inside is as high as a button, and all others are thin:

```cpp
static void DrawProgress(int count, int all)
{
    if (all <= 0)
        return Theme::IndeterminateProgress(480, "Searching");
    const std::string text = std::to_string(count) + " files";
    Theme::Progress((float)count / all, 480, text.c_str(), Theme::ProgressText_Right, "1000 files");
}
```

The last text is the longest one that can be there. With it, the bar keeps its length while the text next to it changes. If the text is inside the bar, you don't need it.

The text next to the bar gets at most half of the width. A longer one ends with "...".

## Lists

![A list of backups with switches and Delete buttons, the last row half visible](theme/list.png)

```cpp
#include <string>
#include <vector>

struct Backup
{
    std::string Name, Text;
    bool        IsKept;
};

static void DrawBackups(std::vector<Backup>* backups)
{
    static constexpr float width = 520, button_width = 90;
    size_t deleted = SIZE_MAX;
    Theme::BeginList("backups", width, (int)backups->size(), 3.5f);
    for (size_t i = 0; i < backups->size(); i++)
    {
        Backup& backup = (*backups)[i];
        const Theme::RowInfo row = { .Name = backup.Name.c_str(), .Text = backup.Text.c_str() };
        const bool is_pressed = Theme::RowSwitch(row, backup.IsKept, button_width, [&]
        {
            if (Theme::ConfirmButton("Delete", ImVec2(button_width, 0)))
                deleted = i;
        });
        if (is_pressed)
            backup.IsKept = !backup.IsKept;
    }
    Theme::EndList();
    if (deleted != SIZE_MAX)
        backups->erase(backups->begin() + deleted);
}
```

Each row has its own ID, which comes from its name. Buttons in different rows can have the same label.

`BeginList` takes the width and number of the rows, and how many of them are visible at once. If there are more, the list can be scrolled, and is a bit wider than its rows. It fades out where it goes on, and people notice that sooner if you end on half a row, like the `3.5f` here. Always call `EndList`.

| Row | Use it for |
|---|---|
| `Row(info, controls_width, draw)` | Only its controls can be pressed. |
| `RowLink(info)` | Opening something. |
| `RowSwitch(info, is_on)` | On or off. |
| `RowChoice(info, is_chosen)` | One of them is in use. |

The last three return true when the row was pressed, and leave the change to you. They can have controls at the right too, with the same two parameters as `Row`.

| Field of `RowInfo` | |
|---|---|
| `Name` | Shown as it is, also with a `##`. |
| `Text`, `Color` | A smaller text below the name, and its color. |
| `HasDot` | A dot in that color before both, for something that can be on or off. |
| `IsDisabled` | The row can't be pressed, but a finger can still scroll the list by it. |
| `Id` | What identifies the row for ImGui, if two can have the same name or the name can change. With `ImGui::PushID` around the row, use `""`. |

In C++17, leave out the `.Name =` and keep the order of the fields: `{ name, text, color }`.

### Around a list

- `Theme::EmptyList(name, width, text)` takes the place of the list when there are no rows. You can leave out the smaller text below the name. See [FTP](../plugins/ftp/main.cpp).
- `Theme::Header(info, width, controls_width, draw)` is a row at the top of the window that says what the window is about. The last two are for buttons, and you can leave them out. See [FTP](../plugins/ftp/main.cpp). If you want a line below it, call `Theme::HeaderLine(width)` next.
- `Theme::Footer(draw)` is a row at the bottom of the window, for buttons that are about the whole list. Draw it last. If you want to explain something there, `Theme::FooterHint(text, width)` puts one or two lines of small text to the left of the buttons. See [Mods](../plugins/mods/main.cpp).
- `Theme::Selectable` is `ImGui::Selectable` for long lists with one line each. With `ImGuiSelectableFlags_SelectOnNav`, moving there with the controller is enough to choose it.

### Searching a list

`Theme::SearchField(hint, &search, width)` is a text field with a cross to clear it. Use it for a list with more than `Theme::SearchedRows`:

1. Draw it right before the list.
2. Pass the number of matching rows to `BeginList`, and the number of hidden ones as the last parameter, so that the window keeps its height.
3. Draw only the rows for which `search.Matches(name)` is true. If there are none, draw a `Placeholder` in the list.

`search` is a `Theme::Search`, which also finds accented and large letters, or an `ImGuiTextFilter`. See [Mods](../plugins/mods/main.cpp) and [Textures](../examples/mod/textures/main.cpp).

## Tables

![A table with a switch, a name and a size in each row](theme/table.png)

`Theme::BeginTable` is `ImGui::BeginTable` with the space that controls need. Use ImGui's own functions for the columns, and call `Theme::EndTable` only if it returned true.

```cpp
static void DrawSaves(std::vector<Backup>* backups)
{
    if (!Theme::BeginTable("saves", 3))
        return;
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 240);
    ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 100);
    ImGui::TableSetupColumn("Keep", ImGuiTableColumnFlags_WidthFixed, 80);
    Theme::TableHeader();
    for (Backup& backup : *backups)
    {
        ImGui::PushID(&backup);
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(backup.Name.c_str());
        ImGui::TableNextColumn();
        Theme::TextRight(Theme::GetSizeText(12400000).c_str());
        ImGui::TableNextColumn();
        Theme::Switch("##keep", &backup.IsKept, 80);
        ImGui::PopID();
    }
    Theme::EndTable();
}
```

- `TableHeader` shows the names of the columns. The controller skips them.
- If the table only has text and no controls, add `ImGuiTableFlags_BordersInnerH`. It draws lines between the rows, and makes them as high as those with controls. See [Folder sizes](../examples/app/folder-sizes/main.cpp).

## Scrolling

You can scroll everything in `Theme` with a finger from anywhere in it, not only with the scrollbar. If two scrollbars are next to each other, the one that the controller scrolls is lighter.

For text, or a list whose rows don't come from here, there is a scroll area:

```cpp
static void DrawNotes(const std::string& notes)
{
    Theme::BeginScrollArea("notes", ImVec2(400, 200));
    ImGui::TextWrapped("%s", notes.c_str());
    Theme::EndScrollArea();
}
```

It's like `ImGui::BeginChild`, but its scrollbar is next to it, in the padding of the window. If its rows have a highlight that is wider than they are, add `Theme::GetScrollbarSpace(rows, shown_rows)` to the width of the area. The results in [Cheats](../plugins/cheats/main.cpp) do this.

With a finger, ImGui's own windows and lists can only be scrolled by the scrollbar. To change that, call `Theme::DragList` after each item. Then call `Theme::DragWindow` last, for the space between the items:

```cpp
static void DrawFiles(const std::vector<std::string>& files, std::string* opened)
{
    ImGui::BeginChild("files", ImVec2(400, 200), ImGuiChildFlags_FrameStyle);
    for (const std::string& file : files)
    {
        if (ImGui::Selectable(file.c_str()) && !Theme::WasDragged())
            *opened = file;
        Theme::DragList();
    }
    Theme::DragWindow();
    ImGui::EndChild();
}
```

`Theme::WasDragged` is true if the finger scrolled the list, and didn't tap the item.

## Pages

![A page with its title, a Back button and three colors](theme/page.png)

`Theme::Page` draws a title and a Back button around your contents. The title can have a smaller text below it, and that can have a color: `{ title, text, color }`. `Page` returns true when someone pressed Back or B. While a list is open or a slider is changed with the controller, B only ends that.

If the page is the first thing in the window, you only see the page's title, because it takes the place of the window's. A window with a cross to close it shows both.

You can have more buttons next to Back. Pass the name of the Back button, the width of yours together and a function that draws them: `Theme::Page(title, width, draw, "Back", 140, draw_buttons)`.

```cpp
static Theme::Color g_Color = Theme::AccentColor;

static bool DrawColor(const char* name, Theme::Color color)
{
    static constexpr float size = Theme::ControlHeight;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool is_pressed = Theme::FlatButton(name, ImVec2(size, size));
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(pos.x + size / 2, pos.y + size / 2), color == g_Color ? 14 : 8, color);
    return is_pressed;
}

static void DrawColors()
{
    static constexpr struct { const char* Name; Theme::Color Color; } colors[] =
    {
        { "Blue", Theme::AccentColor }, { "Green", Theme::GoodColor }, { "Yellow", Theme::BusyColor },
    };
    for (const auto& color : colors)
    {
        if (DrawColor(color.Name, color.Color))
            g_Color = color.Color;
        ImGui::SameLine();
    }
    ImGui::NewLine();
}

static void DrawPages()
{
    static bool is_open, goes_back;
    if (is_open)
    {
        goes_back = Theme::Page({ "Color", "HUD text" }, 480, DrawColors);
        is_open = !goes_back;
        return;
    }
    Theme::Settings rows(480);
    rows.Switch("Show on screen", &g_IsShown);
    is_open = rows.Link("Color");
    if (goes_back)
        ImGui::FocusItem(); // the highlight goes back to where it was
    goes_back = false;
}
```

## Dialogs

![A question with a red and a gray button](theme/dialog.png)

A dialog is in the middle of the screen, and you can't use anything behind it until it's closed.

```cpp
static void DrawDeleteAll(std::vector<Backup>* backups)
{
    if (Theme::Button("Delete all"))
        ImGui::OpenPopup("Delete all backups?");
    if (!Theme::BeginDialog("Delete all backups?"))
        return;
    const bool deletes = Theme::DangerButton("Delete", ImVec2(140, 0));
    ImGui::SameLine();
    const bool is_cancelled = Theme::BackButton("Cancel", ImVec2(140, 0));
    ImGui::SetItemDefaultFocus();
    if (deletes)
        backups->clear();
    if (deletes || is_cancelled)
        ImGui::CloseCurrentPopup();
    Theme::EndDialog();
}
```

- Call `ImGui::OpenPopup` and `Theme::BeginDialog` with the same title in the same window. Call `EndDialog` only if `BeginDialog` returned true.
- B only closes the dialog if it has a `BackButton` or `IsBackPressed` in it. A page behind the dialog stays open.

## Text, colors and sizes

| Text | |
|---|---|
| `TextColored(color, format, ...)` | `ImGui::TextColored` with one of the colors below. |
| `TextWrapped(color, width, format, ...)` | The same with more lines if it's longer than the width, for errors. Use the width of the rows, or 0 for up to the side of the window. |
| `TextRight(text, width)` | Ends at the right side of the column or window, or that far from here. |
| `Label(name, width)` | A name. What you draw next is its value, and starts that far from the name's left side. |
| `Placeholder(text, color)` | In the middle of what is left of the window, if there is nothing else to show. |
| `Message(name, width, text, color)` | Why the window is empty, or what went wrong, with a smaller text below it that says what to do. See the [Plugin Manager](../plugins/plugins/main.cpp). |
| `SmallHint(text, width, color)` | A smaller explanation, dim without a color. Long ones get more lines. |
| `AlignFirstText()` | Before a text at the top of a window, or the space above it looks too large. |
| `GetSizeText(bytes)` | Like `1.5 MB`. |

| Color | Use it for |
|---|---|
| `TextColor` | Text that you draw yourself. |
| `GoodColor` | What is on or works. |
| `BusyColor` | What is still changing, or a warning. |
| `ErrorColor` | What failed. |
| `DimColor` | What is off, and less important text. |
| `AccentColor` | Blue text and thin icons. For blue areas, use `MainColor`. |
| `EditedColor` | Values that the user has changed. |
| `MainColor` | Areas that show what is on, chosen or full, such as a switch or a progress bar, and the background of blue buttons. Text on it is white. |
| `HighlightColor`, `ButtonColor`, `LineColor` | The background of the highlight, of gray buttons, and lines. |
| `MainHoveredColor`, `MainActiveColor` | Blue buttons with the highlight, and while they are held. |

These colors are different in the dark and the light [menu theme](menu-settings.png). `Overlay_GetStatus().LightTheme` says which one is used.

- For text, use `TextColor` instead of `IM_COL32_WHITE`, because nobody can read white in a light window.
- If a color should follow the theme, keep it as a `Theme::Color`. You can define your own with `static constexpr Theme::Color CarColor = { dark, light };`.
- An `ImU32` stays the same when the theme changes, so only convert to it while drawing. Functions like `ImGui::Text` need that too: `ImGui::Text("%08X", ImU32(CarColor))`.
- What is outside of these windows is always dark, like the HUD.
- Game mods stay dark. Apps can call `Theme::SetLight(true)` before opening their windows.

| Size | |
|---|---|
| `ControlHeight` | 40, of buttons and inputs. |
| `RowHeight` | 60, of rows in lists. |
| `Gap` | 12, between two controls. |
| `WindowPadding` | 20, from the side of a window to its contents. |
| `RowPadding` | 10, from what is in a row to the sides of its highlight. |
| `ControlRadius` | 10, of the corners of buttons and inputs. |
| `SmallTextSize` | 16, for `ImGui::PushFont(nullptr, Theme::SmallTextSize)`. |

## Your own controls

`FlatButton` handles touch, controller and highlight, and you draw the rest on top of it, like `DrawColor` [above](#pages). These functions help with that:

- `DrawText(pos, width, text, color)` draws one line of text, which ends with "..." if it's longer than the width.
- `DrawStatusDot`, `DrawChevron`, `DrawSwitch`, `DrawKeyIcon` and `DrawLine` draw at a position on the screen. `Separator` is a line in the window.
- `GetPixelSize` is the size of one pixel in ImGui's coordinates, 2/3 in the overlay. Lines that are a multiple of it stay sharp.

Don't use what is in `Theme::Detail`. It's internal and can change in each version.

## On screen during a game

```cpp
static void DrawHud()
{
    Theme::BeginHud("My plugin hud", 1, 0);
    Theme::TextColored(g_Color, "%s", g_Label);
    Theme::EndHud();
}
```

Set this as `OnDrawHud`. The two numbers are the place on the screen: 0 is left or top, 1 is right or bottom, and 0.5 is the middle. The HUD takes no input and stays behind the menu.

For a message that goes away after a few seconds, send a [notification](plugins.md#notifications) instead.

## Names from v0.10.0

The names from v0.10.0 still work. Windows with `PushTheme()` are always dark, because plugins may draw white text in them. If you want them to follow the menu theme, change the window and its colors to those in `Theme`.

These have another name there, or other parameters:

| v0.10.0 | Now |
|---|---|
| `PushTheme()`, `BeginWindow(title, flags)`, `ImGui::End()`, `PopTheme()` | `Theme::BeginWindow(title, nullptr, flags)`, `Theme::EndWindow()` |
| `BeginHud(...)`, `ImGui::End()` | `Theme::BeginHud(...)`, `Theme::EndHud()` |
| `BeginSetting(name, width, control_width)`, `EndSetting(width)` | A row of `Theme::Settings` |
| `ThemeCheckbox`, `ThemeSlider`, `ThemeCombo` | `Theme::Checkbox`, `Theme::Slider`, `Theme::Choice` |
| `MainButton(label, size, icon)` | `Theme::MainButton(label, size)` or `Theme::MainShortcutButton(label, key, size)` |
| `IconButton(label, width, icon, height)` | `Theme::ShortcutButton(label, key, size)` or `Theme::IconButton(label, key, size)` |
| `ButtonIcon(icon, name)`, `DrawButtonIcon(list, center, icon, color)` | `Theme::KeyIcon(key)`, `Theme::DrawKeyIcon(center, key, color)` |
| `BeginList(name, width, ...)`, with the scrollbar in the width | `Theme::BeginList(name, width, ...)`, with the width of the rows |
| `GetScrollbarSpace(rows, shown_rows)`, with the scrollbar | `Theme::GetScrollbarSpace(rows, shown_rows)`, without it: `Theme::BeginScrollArea` draws it next to the list |
| `DrawRowText`, `RowButton`, `DragArea`, `EndRow` | `Theme::Row`, `Theme::RowLink`, `Theme::RowSwitch`, `Theme::RowChoice` |
| `DrawPage(width, button_width, color, title, text, button, draw)` | `Theme::Page({ title, text, color }, width, draw)` |
| `SmallText`, `RowSpace`, `ButtonHoveredColor` | `Theme::SmallTextSize`, `Theme::RowPadding`, `Theme::HighlightColor` |

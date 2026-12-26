// changes text files line by line with the console's keyboard. text_file.h saves them, and never leaves only half a file

#include "../common/app.h"
#include "../common/widgets.h"
#include "../file-picker/file_picker.h"
#include "text_file.h"

static constexpr off_t MaxSize = 1000000; // each change measures the whole text again
// longer lines are in several parts. the keyboard takes 500 characters, so there is space to type more
static constexpr size_t MaxPart = 400;
static constexpr float LineSpace = 5; // above and below the text of a line

struct Line
{
    size_t Start, Size; // in the text, without the end of the line
    int    Number;      // 0 for the other parts of a long line
    float  Y, Height;
};

struct Change
{
    size_t      Start, Size; // what is there now
    std::string Before;
};

enum class Next { Nothing, Open, Close };

struct Editor
{
    FilePicker          Picker;
    std::string         Path, Text;
    std::string         Message;
    ImU32               MessageColor = 0;
    bool                IsChanged = false;
    std::vector<Change> Changes;      // for undo
    Next                AfterSaving = Next::Nothing;
    bool                IsDone = false;

    std::vector<Line>   Lines;        // empty after each change
    float               NumberWidth = 0, TextX = 0;
    int                 Current = 0;  // the line that the buttons are for
    size_t              NewStart = 0; // the line here becomes the current one after a change
    bool                NeedsFocus = false, IsSecondTap = false;
    float               ScrollY = 0, ViewHeight = 0;

    int                 EditedLine = -1;
    bool                IsNewLine = false, IsFieldActive = false;
    char                Field[500 * 3 + 1]; // utf-8 needs up to 3 bytes for each character of the keyboard
};

// ---- files

static void Open(Editor& e, std::string path)
{
    RestoreTextFile(&path);
    const std::string error = ReadTextFile(path, MaxSize, &e.Text);
    e.Message = error.empty() ? "" : "Can't open: " + error;
    e.MessageColor = ErrorColor;
    if (!error.empty())
        return;
    e.Path = path;
    e.IsChanged = false;
    e.Changes.clear();
    e.Lines.clear();
    e.NewStart = 0;
    e.NeedsFocus = true;
}

static bool Save(Editor& e)
{
    const std::string error = SaveTextFile(e.Path, e.Text);
    e.IsChanged = !error.empty();
    e.Message = e.IsChanged ? "Can't save: " + error : "Saved";
    e.MessageColor = e.IsChanged ? ErrorColor : GoodColor;
    e.NeedsFocus = true;
    return !e.IsChanged;
}

// ---- lines

static void SplitLines(Editor& e, float width)
{
    static constexpr std::string_view mark = "\xEF\xBB\xBF"; // some editors start utf-8 with it. it stays in the file
    const std::string_view text = e.Text;
    int count = 1;
    for (size_t start = text.substr(0, mark.size()) == mark ? mark.size() : 0, number = 1;;)
    {
        const size_t line_end = std::min(text.find('\n', start), text.size());
        const size_t text_end = line_end > start && line_end < text.size() && text[line_end - 1] == '\r' ? line_end - 1 : line_end;
        if (text_end - start > MaxPart)
        {
            const size_t space = text.substr(start, MaxPart).rfind(' ');
            size_t end = start + (space != text.npos ? space + 1 : MaxPart);
            while ((text[end] & 0xC0) == 0x80) // not in the middle of a letter
                end--;
            e.Lines.push_back({ start, end - start, (int)number });
            start = end;
            number = 0;
            continue;
        }
        e.Lines.push_back({ start, text_end - start, (int)number });
        if (line_end == text.size())
            break;
        start = line_end + 1;
        number = ++count;
    }

    e.NumberWidth = ImGui::CalcTextSize(std::string(std::to_string(count).size(), '0').c_str()).x;
    e.TextX = RowSpace + e.NumberWidth + Gap + RowSpace;
    float y = 0;
    for (Line& line : e.Lines)
    {
        const char* start = e.Text.data() + line.Start;
        line.Y = y;
        line.Height = ImGui::CalcTextSize(start, start + line.Size, false, width - e.TextX).y + 2 * LineSpace;
        y += line.Height;
    }
}

static int FindLine(const Editor& e, size_t start)
{
    return std::max<int>(0, std::upper_bound(e.Lines.begin(), e.Lines.end(), start, [](size_t s, const Line& l) { return s < l.Start; }) - e.Lines.begin() - 1);
}

static void SetChanged(Editor& e, size_t new_start)
{
    e.IsChanged = true;
    e.Lines.clear();
    e.NewStart = new_start;
    e.NeedsFocus = true;
    e.Message.clear();
}

static void Replace(Editor& e, size_t start, size_t size, const std::string& text, size_t new_start)
{
    e.Changes.push_back({ start, text.size(), e.Text.substr(start, size) });
    e.Text.replace(start, size, text);
    SetChanged(e, new_start);
}

static void Undo(Editor& e)
{
    const Change change = std::move(e.Changes.back());
    e.Changes.pop_back();
    e.Text.replace(change.Start, change.Size, change.Before);
    SetChanged(e, change.Start);
}

static void DeleteLine(Editor& e)
{
    const size_t index = e.Current;
    const Line& line = e.Lines[index];
    const bool is_last = index + 1 == e.Lines.size();
    size_t start = line.Start, end = line.Start + line.Size;
    // together with its line break. but the last part of a long line leaves that to the part before it
    if (!is_last && (line.Number != 0 || e.Lines[index + 1].Number == 0))
        end = e.Lines[index + 1].Start;
    else if (is_last && line.Number != 0 && index > 0)
        start = e.Lines[index - 1].Start + e.Lines[index - 1].Size;
    if (start != end)
        Replace(e, start, end - start, "", start);
}

// ---- the keyboard, which opens for the field of the line

static void StartEditing(Editor& e, bool is_new)
{
    int index = e.Current;
    while (is_new && index + 1 < (int)e.Lines.size() && e.Lines[index + 1].Number == 0) // below all parts of a long line
        index++;
    const std::string text = is_new ? "" : e.Text.substr(e.Lines[index].Start, e.Lines[index].Size);
    for (const uint8_t* c = (const uint8_t*)text.c_str(); *c != 0;)
    {
        // imgui's fields leave these out: control characters, icons of the console's fonts, and emoji
        uint32_t code;
        c += decode_utf8(&code, c);
        if ((code < 0x20 && code != '\t') || code == 0x7F || (code >= 0xE000 && code <= 0xF8FF) || code > 0xFFFF)
        {
            e.Message = "Can't edit: it has special characters";
            e.MessageColor = ErrorColor;
            return;
        }
    }
    e.Message.clear();
    strcpy(e.Field, text.c_str());
    e.EditedLine = index;
    e.IsNewLine = is_new;
    e.NeedsFocus = true; // the field only gets it in the window that has it already
    e.IsFieldActive = false;
}

static void FinishEditing(Editor& e)
{
    const std::string line_break = e.Text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    std::string text = e.IsNewLine ? line_break : "";
    for (const char* c = e.Field; *c != 0; c++)
        *c == '\n' ? text += line_break : text += *c;
    const Line& line = e.Lines[e.EditedLine];
    const size_t end = line.Start + line.Size;
    if (e.IsNewLine)
        Replace(e, end, 0, text, end + line_break.size());
    else if (e.Text.compare(line.Start, line.Size, text) != 0)
        Replace(e, line.Start, line.Size, text, line.Start);
}

static void DrawField(Editor& e, ImVec2 size)
{
    if (!e.IsFieldActive)
        ImGui::SetKeyboardFocusHere();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(RowSpace, LineSpace));
    const bool is_done = ImGui::InputTextMultiline("##Line", e.Field, sizeof(e.Field), size,
        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_WordWrap);
    ImGui::PopStyleVar();
    const bool was_active = std::exchange(e.IsFieldActive, ImGui::IsItemActive());
    if (is_done)
        FinishEditing(e);
    if (is_done || (was_active && !e.IsFieldActive)) // or it was cancelled
    {
        e.EditedLine = -1;
        e.NeedsFocus = true;
    }
}

// ---- the window

static float GetNewLineHeight() { return ImGui::GetFontSize() + 2 * LineSpace; }

static ImGuiID GetLineId(int index)
{
    ImGui::PushID(index);
    const ImGuiID id = ImGui::GetID("##line");
    ImGui::PopID();
    return id;
}

// the stick and fingers scroll the text without moving the highlight, so that the buttons would change a line that nobody sees
static void KeepCurrentInView(Editor& e)
{
    const float top = ImGui::GetScrollY(), bottom = top + e.ViewHeight;
    const int old = e.Current, count = e.Lines.size();
    while (e.Current + 1 < count && e.Lines[e.Current].Y < top)
        e.Current++;
    while (e.Current > 0 && e.Lines[e.Current].Y + e.Lines[e.Current].Height > bottom)
        e.Current--;
    if (e.Current != old && ImGui::GetCurrentContext()->NavId == GetLineId(old))
        e.NeedsFocus = true;
}

static void DrawNumber(const Editor& e, ImVec2 line, int number, bool is_current)
{
    const std::string text = std::to_string(number);
    const float x = line.x + RowSpace + e.NumberWidth - ImGui::CalcTextSize(text.c_str()).x;
    ImGui::GetWindowDrawList()->AddText(ImVec2(x, line.y + LineSpace), is_current ? ImGui::GetColorU32(ImGuiCol_Text) : DimColor, text.c_str());
}

static void DrawLine(Editor& e, int index, float width)
{
    const Line& line = e.Lines[index];
    const bool is_adding = e.EditedLine >= 0 && e.IsNewLine;
    const bool is_moved = is_adding && index > e.EditedLine; // makes space for the new line
    ImGui::SetCursorPosY(ImGui::GetStyle().FramePadding.y + line.Y + (is_moved ? GetNewLineHeight() : 0));
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::PushID(index);
    const bool is_pressed = ImGui::Selectable("##line", index == e.Current, 0, ImVec2(0, line.Height));
    ImGui::PopID();
    DragList();
    // with a finger, the first tap only chooses the line
    if (ImGui::IsItemClicked())
        e.IsSecondTap = index == e.Current;
    if (ImGui::IsItemFocused())
        e.Current = index;
    if (is_pressed && !WasDragged() && (e.IsSecondTap || !ImGui::IsMouseReleased(ImGuiMouseButton_Left)))
        StartEditing(e, false);

    if (line.Number != 0)
        DrawNumber(e, pos, line.Number + is_moved, index == e.Current && !is_adding);
    const char* start = e.Text.data() + line.Start;
    ImGui::GetWindowDrawList()->AddText(nullptr, 0, ImVec2(pos.x + e.TextX, pos.y + LineSpace), ImGui::GetColorU32(ImGuiCol_Text), start, start + line.Size, width - e.TextX);
}

static void DrawText(Editor& e, float height)
{
    const ImGuiStyle& style = ImGui::GetStyle();
    const float width = ImGui::GetContentRegionAvail().x - 2 * style.FramePadding.x - style.ScrollbarSize;
    if (e.Lines.empty())
    {
        SplitLines(e, width);
        e.Current = FindLine(e, e.NewStart);
    }
    e.ViewHeight = height - 2 * style.FramePadding.y;
    const Line& current = e.Lines[e.Current];
    if (e.NeedsFocus && (current.Y < e.ScrollY || current.Y + current.Height > e.ScrollY + e.ViewHeight))
        ImGui::SetNextWindowScroll(ImVec2(0, std::max(0.0f, current.Y - (e.ViewHeight - current.Height) / 2)));
    const bool is_editing = e.EditedLine >= 0;
    // imgui would only know the height after the first frame
    ImGui::SetNextWindowContentSize(ImVec2(0, e.Lines.back().Y + e.Lines.back().Height + (is_editing && e.IsNewLine ? GetNewLineHeight() : 0)));
    ImGui::BeginChild("Text", ImVec2(0, height), ImGuiChildFlags_FrameStyle | ImGuiChildFlags_NavFlattened);
    e.ScrollY = ImGui::GetScrollY();
    if (!e.NeedsFocus && e.EditedLine < 0)
        KeepCurrentInView(e);
    // it would close a dialog
    if (e.NeedsFocus && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup))
    {
        e.NeedsFocus = false;
        ImGui::FocusWindow(ImGui::GetCurrentWindow());
        ImGui::SetNavID(GetLineId(e.Current), ImGuiNavLayer_Main, ImGui::GetCurrentContext()->CurrentFocusScopeId, ImRect());
    }

    ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableRounding, style.FrameRounding);
    // only the field is highlighted while there is one
    ImGui::PushStyleColor(ImGuiCol_Header, is_editing ? 0 : ButtonColor);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, is_editing ? 0 : ImGui::GetColorU32(ImGuiCol_HeaderHovered));
    // one more on both sides, or the controller wouldn't get there
    const auto is_above = [](float y, const Line& line) { return y < line.Y; };
    const int above = std::upper_bound(e.Lines.begin(), e.Lines.end(), e.ScrollY, is_above) - e.Lines.begin() - 2;
    const int below = std::upper_bound(e.Lines.begin(), e.Lines.end(), e.ScrollY + height, is_above) - e.Lines.begin() + 1;
    for (int i = std::max(above, 0); i < std::min<int>(below, e.Lines.size()); i++)
        DrawLine(e, i, width);
    if (is_editing)
    {
        const Line& line = e.Lines[e.EditedLine];
        const float x = e.TextX - RowSpace;
        ImGui::SetCursorPos(ImVec2(style.FramePadding.x, style.FramePadding.y + line.Y + (e.IsNewLine ? line.Height : 0)));
        if (e.IsNewLine)
        {
            int first = e.EditedLine; // only the first part of a long line has its number
            while (e.Lines[first].Number == 0)
                first--;
            DrawNumber(e, ImGui::GetCursorScreenPos(), e.Lines[first].Number + 1, true);
        }
        ImGui::SetCursorPosX(style.FramePadding.x + x);
        DrawField(e, ImVec2(width - x, e.IsNewLine ? GetNewLineHeight() : line.Height));
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
    ImGui::EndChild();
}

static void DrawMessage(const Editor& e)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_Text, e.MessageColor);
    FilePicker::DrawName(ImVec2(pos.x, pos.y + ImGui::GetStyle().FramePadding.y), ImGui::GetContentRegionAvail().x, e.Message);
    ImGui::PopStyleColor();
}

static void DrawButtons(Editor& e)
{
    static constexpr float width = 110;
    const bool edits = IconButton("Edit", width, 0xE0E0);
    ImGui::SameLine();
    ImGui::SetNextItemShortcut(ImGuiKey_GamepadFaceUp);
    const bool adds = IconButton("Add", width, 0xE0E2);
    ImGui::SameLine();
    ImGui::SetNextItemShortcut(ImGuiKey_GamepadFaceLeft);
    const bool deletes = IconButton("Delete", width, 0xE0E3);
    ImGui::SameLine();
    ImGui::BeginDisabled(e.Changes.empty());
    ImGui::SetNextItemShortcut(ImGuiKey_GamepadL2);
    const bool undoes = IconButton("Undo", width, 0xE0E6);
    ImGui::EndDisabled();
    ImGui::SameLine();
    DrawMessage(e);
    // only one at a time, and not while a line is edited or was changed in this frame
    if (e.EditedLine >= 0 || e.Lines.empty())
        return;
    if (edits || adds)
        StartEditing(e, adds);
    else if (deletes)
        DeleteLine(e);
    else if (undoes)
        Undo(e);
}

static void DoNext(Editor& e, Next next)
{
    if (next == Next::Open)
        e.Picker.Open();
    if (next == Next::Close)
        e.IsDone = true;
}

static void AskToSave(Editor& e, Next next)
{
    if (!e.IsChanged)
        return DoNext(e, next);
    e.AfterSaving = next;
    ImGui::OpenPopup("Save your changes?");
}

static void DrawQuestion(Editor& e)
{
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), 0, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, ImGui::GetStyle().WindowPadding.x);
    const bool is_open = ImGui::BeginPopupModal("Save your changes?", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar();
    if (!is_open)
        return;
    static constexpr ImVec2 size(140, 0);
    const bool saves = MainButton("Save", size);
    ImGui::SetItemDefaultFocus();
    ImGui::SameLine();
    const bool goes_on = ImGui::Button("Don't save", size);
    ImGui::SameLine();
    const bool is_cancelled = BackButton("Cancel", size.x);
    if (saves || goes_on || is_cancelled)
        ImGui::CloseCurrentPopup();
    if (goes_on || (saves && Save(e)))
        DoNext(e, e.AfterSaving);
    ImGui::EndPopup();
}

static void DrawStart()
{
    static constexpr const char* text = "Open a text file of up to 1 MB";
    ImGui::BeginChild("Start", ImVec2(), ImGuiChildFlags_FrameStyle | ImGuiChildFlags_NavFlattened);
    const ImVec2 space = ImGui::GetContentRegionAvail(), size = ImGui::CalcTextSize(text);
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (space.x - size.x) / 2, ImGui::GetCursorPosY() + (space.y - size.y) / 2));
    ImGui::TextDisabled("%s", text);
    ImGui::EndChild();
}

static void DrawWindow(Editor& e, bool closes)
{
    static constexpr float button_width = 110;
    const ImGuiStyle& style = ImGui::GetStyle();
    BeginLargeWindow("Text Editor");
    ImGui::SetNextItemShortcut(ImGuiKey_GamepadL1);
    ImGui::PushStyleColor(ImGuiCol_Button, e.Path.empty() ? MainColor : ButtonColor);
    const bool opens = IconButton("Open", button_width, 0xE0E4);
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (e.Path.empty())
    {
        DrawMessage(e);
        ImGui::NewLine();
        DrawStart();
    }
    else
    {
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float path_width = ImGui::GetContentRegionAvail().x - button_width - style.ItemSpacing.x;
        FilePicker::DrawPath(ImVec2(pos.x, pos.y + style.FramePadding.y), path_width, e.Path);
        ImGui::SetCursorScreenPos(ImVec2(pos.x + path_width + style.ItemSpacing.x, pos.y));
        ImGui::BeginDisabled(!e.IsChanged);
        ImGui::SetNextItemShortcut(ImGuiKey_GamepadR1);
        ImGui::PushStyleColor(ImGuiCol_Button, e.IsChanged ? MainColor : ButtonColor);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, MainHoveredColor);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, MainActiveColor);
        const bool saves = IconButton("Save", button_width, 0xE0E5);
        ImGui::PopStyleColor(3);
        ImGui::EndDisabled();
        if (saves && e.EditedLine < 0)
            Save(e);
        DrawText(e, ImGui::GetContentRegionAvail().y - ControlHeight - style.ItemSpacing.y);
        DrawButtons(e);
    }
    if ((opens || closes) && e.EditedLine < 0)
        AskToSave(e, opens ? Next::Open : Next::Close);
    DrawQuestion(e);
    std::string path;
    if (e.Picker.Draw(&path))
        Open(e, path);
    ImGui::End();
}

int main(int, char**)
{
    App app;
    app.Create();
    app.PlusCloses = false; // asks to save first
    ImGui::GetStyle().Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.6f); // the default makes what is behind the dialog lighter
    ImGui::GetCurrentContext()->ConfigNavWindowingWithGamepad = false;           // or holding y would choose a window
    Editor editor;
    while (!editor.IsDone && app.BeginFrame())
    {
        PushTheme();
        DrawWindow(editor, padGetButtonsDown(&app.Pad) & HidNpadButton_Plus);
        PopTheme();
        app.EndFrame();
    }
    app.Destroy();
    return 0;
}

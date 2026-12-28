// a dialog to choose a file. copy it into your app, it only needs dear imgui and libounce
#pragma once
#include "imgui.h"
#include "imgui_internal.h" // for RenderTextEllipsis, IsMouseDragPastThreshold and the glyphs of icons
#include <switch.h>
#include <algorithm>
#include <iterator>
#include <stdio.h>
#include <string>
#include <strings.h>
#include <utility>
#include <vector>

struct FilePicker
{
    static constexpr float IconSpace = 6; // from the icon of a button to its text
    struct Entry { std::string Name; u64 Size; bool IsFolder; };

    std::string        Folder = "sdmc:/"; // ends with a /
    std::string        LastFile;          // gets the highlight when the dialog opens again
    std::vector<Entry> Entries;
    Result             Error = 0;
    int                NewRow = -1;       // gets the highlight in the next frame
    bool               IsOpening = false;

    // starts in the last folder
    void Open()
    {
        ReadFolder(LastFile);
        IsOpening = true;
    }

    // call it every frame. true once a file was chosen
    bool Draw(std::string* out_path)
    {
        static constexpr const char* title = "Choose a file";
        ImGui::PushID(this); // or two pickers would share the dialog
        if (std::exchange(IsOpening, false))
            ImGui::OpenPopup(title);
        const ImGuiViewport* screen = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(screen->GetCenter(), 0, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(screen->Size.x * 0.6f, screen->Size.y * 0.8f));
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.2f); // of the title
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().WindowPadding.x, 8)); // it starts where the content does
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1); // some themes have none
        const bool is_open = ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
        ImGui::PopStyleVar(2);
        ImGui::PopFont();
        if (!is_open)
        {
            ImGui::PopID();
            return false;
        }

        ImGui::PushStyleVarY(ImGuiStyleVar_FramePadding, ImGui::GetFontSize() / 2); // buttons and rows are large enough for a finger
        const bool is_root = Folder.find('/') == Folder.size() - 1;
        bool goes_up = false, is_done = false;
        DrawHeader(is_root, &goes_up, &is_done);
        // while there is a shortcut for b, imgui doesn't use it to leave the list
        if (ImGui::Shortcut(ImGui::GetIO().ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight))
            (is_root ? is_done : goes_up) = true;
        const Entry* pressed = DrawList();
        ImGui::PopStyleVar();

        const bool is_chosen = pressed != nullptr && !pressed->IsFolder;
        if (is_chosen)
        {
            LastFile = pressed->Name;
            *out_path = Folder + LastFile;
        }
        else if (pressed != nullptr)
        {
            Folder += pressed->Name + "/";
            ReadFolder("");
        }
        else if (goes_up)
        {
            const size_t start = Folder.rfind('/', Folder.size() - 2) + 1;
            const std::string name = Folder.substr(start, Folder.size() - start - 1);
            Folder.resize(start);
            ReadFolder(name);
        }
        if (is_chosen || is_done)
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        ImGui::PopID();
        return is_chosen;
    }

    static std::string GetSizeText(u64 size)
    {
        static constexpr const char* units[] = { "B", "KB", "MB", "GB" };
        double value = size;
        size_t unit = 0;
        for (; value >= 1000 && unit + 1 < std::size(units); unit++)
            value /= 1000;
        char text[32];
        snprintf(text, sizeof(text), "%.*f %s", unit == 0 ? 0 : 1, value, units[unit]);
        return text;
    }

    // leaves out folders at the start if it's too long, because the end of a path says the most
    static void DrawPath(ImVec2 pos, float width, const std::string& path)
    {
        std::string text = path;
        for (size_t slash = path.find('/'); slash + 1 < path.size() && ImGui::CalcTextSize(text.c_str()).x > width;)
        {
            text = "..." + path.substr(slash);
            slash = std::min(path.find('/', slash + 1), path.size());
        }
        DrawName(pos, width, text);
    }

    // ends with ... if it's too long
    static void DrawName(ImVec2 pos, float width, const std::string& name)
    {
        const ImVec2 end(pos.x + width, pos.y + ImGui::GetFontSize() * 2); // letters of some fonts are higher than their size
        ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, end, end.x, name.c_str(), name.c_str() + name.size(), nullptr);
    }

    // in one go, which takes a moment for thousands of files. the highlight goes to the entry with that name, or the first one
    void ReadFolder(const std::string& name)
    {
        ImGui::SetNavCursorVisible(!ImGui::IsMouseReleased(ImGuiMouseButton_Left)); // a controller needs it, a finger doesn't
        Entries.clear();
        NewRow = 0;
        Error = ReadEntries();
        std::sort(Entries.begin(), Entries.end(), [](const Entry& a, const Entry& b)
        {
            return a.IsFolder != b.IsFolder ? a.IsFolder : strcasecmp(a.Name.c_str(), b.Name.c_str()) < 0;
        });
        for (size_t i = 0; i < Entries.size(); i++)
            if (Entries[i].Name == name)
                NewRow = i;
    }

    // not with readdir, which leaves out the sizes. stat would have to open each file
    Result ReadEntries()
    {
        FsFileSystem* card;
        char path[FS_MAX_PATH];
        if (fsdevTranslatePath(Folder.c_str(), &card, path) != 0) // too long
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        FsDir folder;
        Result rc = fsFsOpenDirectory(card, path, FsDirOpenMode_ReadDirs | FsDirOpenMode_ReadFiles, &folder);
        if (R_FAILED(rc))
            return rc;
        std::vector<FsDirectoryEntry> entries(64);
        s64 count = 0;
        do
        {
            rc = fsDirRead(&folder, &count, entries.size(), entries.data());
            for (s64 i = 0; R_SUCCEEDED(rc) && i < count; i++)
                Entries.push_back({ entries[i].name, (u64)entries[i].file_size, entries[i].type == FsDirEntryType_Dir });
        }
        while (R_SUCCEEDED(rc) && count > 0);
        fsDirClose(&folder);
        return rc;
    }

    // with the icon of the button that goes back, if the font has it and that button does the same
    static bool DrawBackButton(const char* label, float width, bool has_icon)
    {
        const ImWchar icon = ImGui::GetIO().ConfigNavSwapGamepadButtons ? 0xE0E1 : 0xE0E0; // b or a
        has_icon = has_icon && ImGui::GetFont()->IsGlyphInFont(icon);
        const float text_width = ImGui::CalcTextSize(label).x, icon_width = has_icon ? ImGui::GetFontSize() + IconSpace : 0;
        // the text moves to the right, so that both together are in the middle
        ImGui::PushStyleVarX(ImGuiStyleVar_ButtonTextAlign, 0.5f + icon_width / 2 / (width - 2 * ImGui::GetStyle().FramePadding.x - text_width));
        const bool is_pressed = ImGui::Button(label, ImVec2(width, 0));
        ImGui::PopStyleVar();
        if (has_icon)
        {
            // not as text, the console's fonts have another baseline than imgui's
            const ImFontGlyph* glyph = ImGui::GetFontBaked()->FindGlyph(icon);
            const ImVec2 size(glyph->X1 - glyph->X0, glyph->Y1 - glyph->Y0), center = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()).GetCenter();
            const ImVec2 pos(ImFloor(center.x - (text_width + IconSpace + size.x) / 2), ImFloor(center.y + 1 - size.y / 2)); // letters are a bit below the middle
            ImGui::GetWindowDrawList()->AddImage(ImGui::GetIO().Fonts->TexRef, pos, ImVec2(pos.x + size.x, pos.y + size.y), ImVec2(glyph->U0, glyph->V0),
                                                 ImVec2(glyph->U1, glyph->V1), ImGui::GetColorU32(ImGuiCol_Text, 0.6f));
        }
        return is_pressed;
    }

    void DrawHeader(bool is_root, bool* goes_up, bool* is_cancelled)
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float button_width = ImGui::CalcTextSize("Cancel").x + ImGui::GetFontSize() + IconSpace + 4 * style.FramePadding.x;
        if (NewRow >= 0 && Entries.empty())
            ImGui::SetKeyboardFocusHere();
        ImGui::BeginDisabled(is_root);
        *goes_up = DrawBackButton("Up", button_width, !is_root);
        ImGui::EndDisabled();
        ImGui::SameLine();
        const float path_width = ImGui::GetContentRegionAvail().x - button_width - style.ItemSpacing.x;
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        DrawPath(ImVec2(pos.x, pos.y + style.FramePadding.y), path_width, Folder);
        ImGui::SetCursorScreenPos(ImVec2(pos.x + path_width + style.ItemSpacing.x, pos.y));
        *is_cancelled = DrawBackButton("Cancel", button_width, is_root);
    }

    // returns the entry that was pressed
    const Entry* DrawList()
    {
        if (R_FAILED(Error))
            ImGui::TextColored(ImVec4(1, 0.51f, 0.43f, 1), Entries.empty() ? "Can't read this folder: 0x%x" : "Can't read all of this folder: 0x%x", Error);

        // imgui would only know the height and scroll after the first frame of a folder
        const float row_height = ImGui::GetFrameHeight();
        ImGui::SetNextWindowContentSize(ImVec2(0, Entries.size() * row_height));
        if (NewRow >= 0)
            ImGui::SetNextWindowScroll(ImVec2(0, std::max(0.0f, (NewRow + 0.5f) * row_height - ImGui::GetContentRegionAvail().y / 2)));
        ImGui::BeginChild("list", ImVec2(), ImGuiChildFlags_FrameStyle | ImGuiChildFlags_NavFlattened);
        if (Entries.empty() && R_SUCCEEDED(Error))
            ImGui::TextDisabled("This folder is empty");
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(16, 0)); // the highlight is wider than the text by half of it on each side
        ImGui::PushStyleVar(ImGuiStyleVar_SelectableRounding, ImGui::GetStyle().FrameRounding);
        ImGui::PushID(Folder.c_str()); // or a row of the last folder would pass on its highlight for a frame
        const Entry* pressed = nullptr;
        ImGuiListClipper clipper;
        clipper.Begin(Entries.size(), row_height);
        while (clipper.Step())
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
            {
                if (i == NewRow)
                    ImGui::SetKeyboardFocusHere();
                if (DrawEntry(i, row_height))
                    pressed = &Entries[i];
            }
        ImGui::PopID();
        ImGui::PopStyleVar(2);
        ImGui::EndChild();
        NewRow = -1;
        return pressed;
    }

    // true when it was pressed
    bool DrawEntry(int index, float height)
    {
        const Entry& entry = Entries[index];
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x, text_y = pos.y + ImGui::GetStyle().FramePadding.y;
        ImGui::PushID(index);
        const bool is_pressed = ImGui::Selectable("##entry", false, ImGuiSelectableFlags_NoAutoClosePopups, ImVec2(0, height));
        ImGui::PopID();

        // a finger scrolls the list, and only a tap opens something. imgui on its own only scrolls with the bar
        const bool is_touched = ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseReleased(ImGuiMouseButton_Left);
        const bool is_dragged = is_touched && ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left, ImGui::GetFontSize() / 2);
        if (is_dragged && ImGui::IsItemActive())
            ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetIO().MouseDelta.y);

        // not as the label, where a ## hides the rest
        const float size_width = ImGui::CalcTextSize("1000.0 MB").x + ImGui::GetStyle().ItemSpacing.x;
        DrawName(ImVec2(pos.x, text_y), width - size_width, entry.IsFolder ? entry.Name + "/" : entry.Name);
        if (!entry.IsFolder)
        {
            const std::string size = GetSizeText(entry.Size);
            const float x = pos.x + width - ImGui::CalcTextSize(size.c_str()).x;
            ImGui::GetWindowDrawList()->AddText(ImVec2(x, text_y), ImGui::GetColorU32(ImGuiCol_Text), size.c_str());
        }
        return is_pressed && !is_dragged;
    }
};

// the parts of the theme that do more than draw

#define IMGUI_DEFINE_MATH_OPERATORS
#include "../check.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "log.h"
#include "nx2-imgui/theme.h"
#include "ui.h"
#include <functional>
#include <string>
#include <type_traits>
#include <utility>

// v0.10.0 callers can also pass these as callbacks
static_assert(std::is_same_v<decltype(&EndRow), void (*)(ImVec2)>);
static_assert(std::is_same_v<decltype(&SmallHint), void (*)(const char*)>);

static u64 g_Ns = 1000000000;
u64 armGetSystemTick() { return g_Ns; }
u64 armTicksToNs(u64 tick) { return tick; }
void Overlay_Log(const char*, ...) {}

static std::function<void()> g_Draw;

static void Frames(const InputState& in, int count)
{
    while (count-- > 0)
    {
        g_Ns += 16666667;
        Ui_Draw(in, { .Width = 1920, .Height = 1080 }, []
        {
            ImGui::SetNextWindowPos(ImVec2(100, 100));
            Theme::BeginWindow("test");
            g_Draw();
            Theme::EndWindow();
        });
    }
}

static void Show(std::function<void()> draw)
{
    g_Draw = std::move(draw);
    Frames({}, 5);
}

static void Press(u64 buttons)
{
    Frames({ .Buttons = buttons }, 3);
    Frames({}, 5);
}

static void Tap(ImVec2 pos)
{
    Frames({ .Touching = true, .TouchX = pos.x, .TouchY = pos.y }, 3);
    Frames({}, 5);
}

static ImRect GetItem() { return ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()); }

static void CheckDialog()
{
    static bool is_open, opens, goes_back;
    static int answers, presses;
    static ImRect behind;
    opens = true;
    Show([]
    {
        goes_back |= Theme::Page({ "Page" }, 400, []
        {
            presses += Theme::Button("Behind", ImVec2(400, 300));
            behind = GetItem();
            if (std::exchange(opens, false))
                ImGui::OpenPopup("Sure?");
            is_open = Theme::BeginDialog("Sure?");
            if (!is_open)
                return;
            if (Theme::Button("Yes"))
                answers++;
            if (Theme::BackButton("No"))
                ImGui::CloseCurrentPopup();
            Theme::EndDialog();
        });
    });
    const ImGuiWindow* window = ImGui::FindWindowByName("Sure?");
    const ImVec2 center = window->Rect().GetCenter();
    Check(is_open && fabsf(center.x - 640) <= 1 && fabsf(center.y - 360) <= 1, "a dialog opens in the middle of the screen");
    Tap(behind.Min + ImVec2(10, 10));
    Check(is_open && presses == 0, "what is behind it can't be pressed");
    Press(HidNpadButton_A);
    Check(is_open && answers == 1, "a presses its first button");
    Press(HidNpadButton_B);
    Check(!is_open && !goes_back, "b closes it, and the page stays open");
    Press(HidNpadButton_B);
    Check(goes_back, "the next one goes back");
}

static void CheckBack()
{
    static bool is_open;
    static int backs;
    static ImRect choice;
    Show([]
    {
        static int value;
        static constexpr const char* names[] = { "One", "Two" };
        Theme::Settings(400).Choice("Number", &value, 2, [](int i) { return names[i]; });
        choice = GetItem();
        is_open = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
        backs += Theme::IsBackPressed();
    });
    Tap(ImVec2(choice.Max.x - 20, choice.GetCenter().y));
    const bool was_open = is_open;
    Press(HidNpadButton_B);
    Check(was_open && !is_open && backs == 0, "without a button for it, b that closes a list doesn't go back either");
    Press(HidNpadButton_B);
    Check(backs == 1, "the next one does, once");
}

static void CheckSearchField()
{
    static Theme::Search search;
    static bool has_changed;
    static ImRect field, next;
    search = { "abc" };
    Show([]
    {
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        has_changed |= Theme::SearchField("Search", &search, 300);
        field = ImRect(pos, pos + ImVec2(300, Theme::ControlHeight));
        ImGui::SameLine();
        ImGui::Button("next");
        next = GetItem();
    });
    Check(next.Min.x == field.Max.x + Theme::Gap && !has_changed, "what is next to a search starts after its cross");
    Tap(field.Max - ImVec2(20, 20));
    Check(search.Text[0] == 0 && has_changed, "the cross clears it");
    Check(next.Min.x == field.Max.x + Theme::Gap, "and what is next to it stays there");
}

// the names of cheats come from files that can have any encoding
static void CheckMatches()
{
    static constexpr Theme::Search search = { "illimit" }, behind = { "x" };
    Check(search.Matches("Énergie ILLIMITÉE") && !search.Matches("Énergie"), "a search finds large letters and accents");
    // what is in the memory behind it isn't part of the name
    static constexpr char name[] = "Vies illimit\xE9\0x illimit";
    Check(search.Matches(name) && !behind.Matches(name), "and also if the last letter is cut off");
}

static void CheckText()
{
    Check(Theme::GetSizeText(0) == "0 B" && Theme::GetSizeText(42) == "42 B" && Theme::GetSizeText(1000) == "1.0 KB", "small files show their size in bytes");
    static const std::string text(200, 'a');
    static ImRect item;
    Show([]
    {
        Theme::TextWrapped(Theme::ErrorColor, 300, "%s", text.c_str());
        item = GetItem();
    });
    Check(ImGui::FindWindowByName("test")->Size.x <= 300 + 2 * Theme::WindowPadding && item.GetHeight() > 2 * ImGui::GetFontSize(), "a long text gets more lines, and not a wider window");

    static float ends[2], values[2];
    Show([]
    {
        for (const int i : { 0, 1 })
        {
            Theme::Label(i == 0 ? "a" : "longer", 100);
            values[i] = ImGui::GetCursorScreenPos().x;
            Theme::TextRight(i == 0 ? "1" : "1000", 200);
            ends[i] = GetItem().Max.x;
        }
    });
    Check(values[0] == values[1] && ends[0] == ends[1] && ends[0] == values[0] + 200, "values start below each other, and numbers end there");
}

static void CheckSettings()
{
    static const std::string prefix(160, 'x');
    static ImGuiID ids[2];
    static int values[2];
    Show([]
    {
        for (int i = 0; i < 2; i++)
        {
            ImGui::SetNextItemWidth(160);
            Theme::Slider(("Volume##" + prefix + std::to_string(i)).c_str(), &values[i], 0, 100);
            ids[i] = ImGui::GetItemID();
        }
    });
    Check(ids[0] && ids[0] != ids[1], "sliders with long hidden ids stay independent");

    static constexpr float width = 300;
    static const std::string name(60, 'W');
    static bool on;
    static ImRect row;
    Show([]
    {
        Theme::Settings rows(width);
        rows.Switch(name.c_str(), &on);
        row = GetItem();
        rows.Link("Another long setting that won't fit", "A long value that won't fit either");
    });
    // the hit area fits even when the text doesn't
    float right = 0;
    bool has_value = false;
    for (const ImDrawVert& vertex : ImGui::FindWindowByName("test")->DrawList->VtxBuffer)
    {
        if (vertex.pos.y > row.Min.y && vertex.pos.y < row.Max.y && vertex.col == Theme::TextColor)
            right = ImMax(right, vertex.pos.x);
        if (vertex.pos.y > row.Max.y && vertex.pos.y < row.Max.y + Theme::Settings::Height && vertex.col == Theme::DimColor && vertex.pos.x < row.Max.x - 32)
            has_value = true;
    }
    Check(right > row.Min.x && right < row.Max.x - Theme::SwitchSize.x && has_value, "long names leave room for the switch and the link value");
    Tap(row.Min + ImVec2(12, 12));
    Check(on, "the whole row is still tappable");

    static char input[16];
    static ImGuiID field;
    Show([]
    {
        Theme::Settings(width).Field("Profile###name", 150, [](const char* id) { return ImGui::InputText(id, input, sizeof(input)); });
        field = ImGui::GetItemID();
        row = GetItem();
    });
    Tap(ImVec2(row.Min.x - 80, row.GetCenter().y));
    Check(ImGui::GetActiveID() == field, "tapping a field label with a stable ID focuses its input");
    Press(HidNpadButton_B);

    static ImRect next;
    static bool is_open;
    Show([]
    {
        static int value;
        static constexpr const char* names[] = { "One", "Two" };
        Theme::Settings rows(width);
        rows.Choice("Number", &value, 2, [](int i) { return names[i]; }, { { ImGuiKey_GamepadL2, ImGuiKey_GamepadBack }, "does it too" });
        row = GetItem();
        rows.Link("Next");
        next = GetItem();
        is_open = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
    });
    Check(row.GetWidth() == width && row.GetHeight() == Theme::RowHeight && next.Min.y == row.Max.y, "a choice with buttons in its hint is still one row, with space for both lines");
    Tap(ImVec2(row.Min.x + 12, row.Max.y - 8));
    Check(is_open, "tapping the hint opens the choices");
    Press(HidNpadButton_B);
}

// what is blue in the window
static ImRect GetFilled()
{
    ImRect filled(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
    for (const ImDrawVert& vertex : ImGui::FindWindowByName("test")->DrawList->VtxBuffer)
        if (vertex.col == Theme::MainColor || vertex.col == Theme::AccentColor)
            filled.Add(vertex.pos);
    return filled;
}

static void CheckProgress()
{
    static constexpr float left = 100 + Theme::WindowPadding, right = left + 400;
    static const char* text;
    static ImRect item;
    float width = 0;
    for (const char* t : { "1 file", "1000 files" })
    {
        text = t;
        Show([]
        {
            Theme::Progress(0.5f, 400, text, Theme::ProgressText_Right, "1000 files");
            item = GetItem();
        });
        Check(item.Max.x == right, "the text next to a progress ends at its right side");
        Check(width == 0 || GetFilled().GetWidth() == width, "and the bar stays as long as it was");
        width = GetFilled().GetWidth();
    }
    Show([] { Theme::Progress(0.5f, 400, text); });
    Check(fabsf(GetFilled().Max.x - (left + 200)) <= 1, "a text inside the bar takes no space from it");

    for (const auto place : { Theme::ProgressText_Inside, Theme::ProgressText_Right })
    {
        Show([place]
        {
            Theme::Progress(0.5f, 160, "Copying a very long file name", place);
            item = GetItem();
        });
        Check(GetFilled().GetWidth() > 0 && item.Max.x == left + 160 && ImGui::FindWindowByName("test")->ContentSize.x == 160,
              "a long label leaves room for progress and keeps the requested width");
    }

    g_Draw = [] { Theme::IndeterminateProgress(400, "Searching"); };
    float min = FLT_MAX, max = 0, longest_step = 0, last = 0;
    for (int i = 0; i < 200; i++)
    {
        Frames({}, 1);
        const ImRect filled = GetFilled();
        if (i > 0)
            longest_step = ImMax(longest_step, fabsf(filled.Min.x - last));
        last = filled.Min.x;
        min = ImMin(min, filled.Min.x);
        max = ImMax(max, filled.Max.x);
    }
    Check(min >= left - 1 && min < left + 3 && max <= right + 1 && max > right - 3, "without an amount, it moves from one side to the other");
    Check(longest_step < 20, "and back, without a jump");
}

static void CheckConfirmButton()
{
    static int confirmed;
    static bool is_shown = true;
    static ImRect button;
    static ImVec2 size;
    static std::string text;
    Show([]
    {
        if (!is_shown)
            return;
        ImGui::LogToBuffer();
        confirmed += Theme::ConfirmButton("Delete all of them", size);
        text = ImGui::GetCurrentContext()->LogBuffer.c_str();
        ImGui::LogFinish();
        button = GetItem();
        Theme::Button("other");
    });
    const auto says = [](const char* part) { return text.find(part) != std::string::npos; };
    const float width = button.GetWidth();
    Press(HidNpadButton_Down);
    Press(HidNpadButton_Up);
    Press(HidNpadButton_A);
    Check(confirmed == 0 && says("Are you sure?") && button.GetWidth() == width, "the first press only asks, in a button of the same size");
    Press(HidNpadButton_A);
    Check(confirmed == 1 && says("Delete all of them"), "the second one confirms it");
    Press(HidNpadButton_A);
    Press(HidNpadButton_Down);
    Press(HidNpadButton_Up);
    Press(HidNpadButton_A);
    Check(confirmed == 1, "it asks again after going away, and after it was confirmed");
    Press(HidNpadButton_Down);
    Tap(button.GetCenter());
    const bool only_asked = confirmed == 1;
    Tap(button.GetCenter());
    Check(only_asked && confirmed == 2, "a finger can do the same");

    Press(HidNpadButton_Up); // only brings the highlight back
    Press(HidNpadButton_A);
    const bool asks = says("Are you sure?");
    Ui_Reopen();
    Frames({}, 1);
    Check(asks && says("Delete all of them"), "the question is gone when the menu is opened again");
    Press(HidNpadButton_A);
    is_shown = false;
    Frames({}, 1);
    is_shown = true;
    Frames({}, 1);
    Check(says("Delete all of them") && confirmed == 2, "or when its page is");
    size.x = 90;
    Press(HidNpadButton_A);
    Check(says("Sure?") && !says("Are you") && button.GetWidth() == 90, "a small button asks with less text");
}

static void CheckWidth()
{
    const auto measure = [](std::function<void()> draw)
    {
        static ImVec2 size;
        Show([=]
        {
            draw();
            const ImGuiWindow* window = ImGui::GetCurrentWindow();
            size = ImVec2(window->DC.CursorMaxPos.x - window->DC.CursorStartPos.x, window->DC.CursorMaxPos.y - window->DC.CursorStartPos.y);
        });
        return size;
    };
    Check(measure([] { Theme::Header({ "a" }, 400); }).x == 400, "a header is as wide as it should be, also without controls");
    const ImVec2 small = measure([] { Theme::Message("a", 400, "b"); });
    const ImVec2 large = measure([] { Theme::Message("a", 400, "a text that is too long for one line of a window that is only this wide"); });
    Check(small.x == 400 && large.x == 400 && large.y > small.y, "so is a message, and a long one gets more lines");
}

static void CheckClippedRows()
{
    static int count, vertices;
    const auto draw = []
    {
        Theme::BeginList("switches", 400, count, 3.5f);
        for (int i = 0; i < count; i++)
        {
            ImGui::PushID(i);
            Theme::RowSwitch({ "Feature", "Description" }, false);
            ImGui::PopID();
        }
        vertices = ImGui::GetWindowDrawList()->VtxBuffer.Size;
        Theme::EndList();
    };
    count = 8;
    Show(draw);
    const int visible = vertices;
    count = 100;
    Show(draw);
    Check(visible > 0 && vertices == visible, "offscreen switches don't add vertices to the picture");

    static ImU32 expected;
    Show([]
    {
        ImGui::BeginDisabled();
        expected = ImGui::GetColorU32(ImGuiCol_Text);
        ImGui::SetNextItemWidth(400);
        Theme::RowLink({ "Unavailable" });
        ImGui::EndDisabled();
    });
    const auto& drawn = ImGui::FindWindowByName("test")->DrawList->VtxBuffer;
    Check(std::any_of(drawn.begin(), drawn.end(), [](const ImDrawVert& v) { return v.col == expected; }),
          "a disabled row dims its label just once");
}

static void CheckDisabledSlider()
{
    static ImU32 filled, empty;
    static ImRect box;
    Show([]
    {
        static float value = 0.5f;
        ImGui::BeginDisabled();
        filled = ImGui::GetColorU32(Theme::AccentColor);
        empty = ImGui::GetColorU32(Theme::Detail::TrackColor);
        Theme::Slider("Volume", &value, 0.0f, 1.0f);
        box = GetItem();
        ImGui::EndDisabled();
    });
    float filled_end = 0, empty_start = FLT_MAX;
    for (const ImDrawVert& v : ImGui::FindWindowByName("test")->DrawList->VtxBuffer)
    {
        if (v.col == filled)
            filled_end = ImMax(filled_end, v.pos.x);
        else if (v.col == empty)
            empty_start = ImMin(empty_start, v.pos.x);
    }
    const float handle = box.GetCenter().x, radius = Theme::Detail::HandleSize / 2;
    Check(filled_end > box.Min.x && filled_end < handle - radius + 1.5f && empty_start < box.Max.x && empty_start > handle + radius - 1.5f,
          "the track doesn't show through the handle of a disabled slider");
}

static void CheckPageTitle()
{
    static bool is_first;
    static float page, body, back_middle;
    static int backs;
    const auto draw = []
    {
        if (!is_first)
            ImGui::TextUnformatted("Above");
        page = ImGui::GetCursorPosY();
        backs += Theme::Page({ "Page" }, 400, []
        {
            body = ImGui::GetCursorScreenPos().y;
            ImGui::Dummy(ImVec2(400, 100));
        });
        back_middle = GetItem().GetCenter().y;
    };
    is_first = true;
    Show(draw);
    const ImGuiWindow* window = ImGui::FindWindowByName("test");
    const float height = window->Size.y;
    const bool is_in_title = body < window->InnerRect.Min.y + Theme::RowHeight / 2;
    Tap(ImVec2(window->Pos.x + Theme::WindowPadding + 400 - 20, window->Pos.y + Theme::WindowPadding + Theme::ControlHeight / 2));
    Check(is_in_title && backs == 1, "at the top of a window, a page has its title and its button in the place of the window's title");
    is_first = false;
    Show(draw);
    Check(body > window->InnerRect.Min.y + Theme::RowHeight && window->Size.y > height + Theme::RowHeight / 2, "below something else, it leaves that one alone");
}

static void CheckFades()
{
    static ImGuiWindow* list;
    Show([]
    {
        Theme::BeginList("rows", 400, 10, 3.5f);
        for (const char* name : { "a", "b", "c", "d", "e", "f", "g", "h", "i", "j" })
            Theme::RowLink({ name });
        list = ImGui::GetCurrentWindow();
        Theme::EndList();
    });
    // what is drawn in the color of the menu, over the rows
    const auto has_fade = [](float y)
    {
        for (const ImDrawVert& v : list->DrawList->VtxBuffer)
            if (v.col == Theme::Detail::MenuColor && v.pos.y == y)
                return true;
        return false;
    };
    const auto is_faded = [&](bool top, bool bottom) { return has_fade(list->InnerRect.Min.y) == top && has_fade(list->InnerRect.Max.y) == bottom; };
    const auto scroll = [](float y)
    {
        ImGui::SetScrollY(list, y);
        Frames({}, 3);
    };
    const bool at_top = is_faded(false, true);
    scroll(100);
    const bool in_middle = is_faded(true, true);
    scroll(list->ScrollMax.y);
    Check(at_top && in_middle && is_faded(true, false), "a list fades out where there is more of it");
    for (int i = 0; i < 12; i++)
        Press(HidNpadButton_Up);
    const bool on_first = is_faded(false, true);
    for (int i = 0; i < 3; i++)
        Press(HidNpadButton_Down);
    const ImRect row = ImGui::WindowRectRelToAbs(list, list->NavRectRel[0]);
    Check(on_first && list->Scroll.y > 0 && row.Max.y > list->InnerRect.Max.y - 26 && !has_fade(list->InnerRect.Max.y), "but not over the highlight");
}

static void CheckEmptyList()
{
    static float height;
    const auto measure = [](std::function<void()> draw)
    {
        Show([=]
        {
            const float top = ImGui::GetCursorPosY();
            draw();
            height = ImGui::GetCursorPosY() - top;
        });
        return height;
    };
    const float one_row = measure([]
    {
        Theme::BeginList("list", 400, 1, 3.5f);
        Theme::RowLink({ "a" });
        Theme::EndList();
    });
    Check(measure([] { Theme::EmptyList("No rows", 400); }) == one_row, "without rows, a list is as high as with one");
    static ImRect text;
    static ImGuiWindow* list;
    Show([]
    {
        Theme::BeginList("list", 400, 0, 6.5f, 12);
        Theme::Placeholder("Nothing found");
        text = GetItem();
        list = ImGui::GetCurrentWindow();
        Theme::EndList();
    });
    Check(fabsf(text.GetCenter().y - list->InnerRect.GetCenter().y) <= 1 && list->ScrollMax.y == 0, "if a search hides all of its rows, a text can be in the middle of it");
}

int main()
{
    Ui_Init();
    CheckDialog();
    CheckBack();
    CheckSearchField();
    CheckMatches();
    CheckText();
    CheckProgress();
    CheckConfirmButton();
    CheckWidth();
    CheckClippedRows();
    CheckDisabledSlider();
    CheckPageTitle();
    CheckFades();
    CheckEmptyList();
    CheckSettings();
    ImGui::DestroyContext();
    return CheckResult();
}

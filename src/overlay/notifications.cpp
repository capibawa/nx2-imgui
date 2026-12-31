#define IMGUI_DEFINE_MATH_OPERATORS
#include "notifications.h"
#include "imgui.h"
#include "nx2-imgui/theme/style.h"
#include <algorithm>
#include <atomic>
#include <vector>

static constexpr size_t MaxShown = 3, MaxWaiting = 16; // together with those that are shown
static constexpr u32 UsualMs = 4000, ErrorMs = 8000, MaxMs = 30000;

static constexpr u32 ComeMs = 220, LeaveMs = 180; // part of the time that they are on screen
static constexpr u64 MaxStepMs = 33;              // so that nobody misses how it comes if the first picture takes long
static constexpr float MoveBy = 10;               // they come from above, and leave that way

struct Entry
{
    LinkNotification What;
    u64              ShownMs;
    u64              ComesMs; // since it's on screen, or is again

    u64  GetLeftMs() const;
    bool IsMoving() const { return ComesMs < ComeMs || GetLeftMs() < LeaveMs; }
};

static Mutex               g_Lock;
static std::vector<Entry>  g_Waiting; // the first MaxShown are on screen, or will be next. needs the lock
static std::atomic<size_t> g_Count;   // of them

// only for the thread that draws
static std::vector<Entry>            g_Shown;
static std::vector<NotificationCard> g_Cards;
static unsigned int                  g_CardsStart;
static u64                           g_UpdatedAt;

static u32 GetDuration(const LinkNotification& notification)
{
    if (notification.DurationMs != 0)
        return std::min(notification.DurationMs, MaxMs);
    return notification.Type == OverlayNotification_Error ? ErrorMs : UsualMs;
}

u64 Entry::GetLeftMs() const { return GetDuration(What) - std::min<u64>(ShownMs, GetDuration(What)); }

Result Notifications_Add(const LinkNotification& notification)
{
    mutexLock(&g_Lock);
    const bool has_room = g_Waiting.size() < MaxWaiting;
    if (has_room)
        g_Waiting.push_back({ notification, 0, 0 });
    g_Count = g_Waiting.size();
    mutexUnlock(&g_Lock);
    return has_room ? 0 : MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
}

bool Notifications_IsEmpty() { return g_Count == 0; }

bool Notifications_Update(u64 now, bool was_shown)
{
    const u64 passed = was_shown ? now - g_UpdatedAt : 0, step = std::min(passed, MaxStepMs);
    g_UpdatedAt = now;
    if (g_Count == 0 && g_Shown.empty())
        return false;
    const bool was_moving = Notifications_AreMoving();
    mutexLock(&g_Lock);
    for (size_t i = 0; i < g_Shown.size(); i++)
    {
        g_Waiting[i].ShownMs += passed;
        g_Waiting[i].ComesMs = was_shown ? g_Waiting[i].ComesMs + step : 0;
    }
    const size_t removed = std::erase_if(g_Waiting, [](const Entry& entry) { return entry.ShownMs >= GetDuration(entry.What); });
    g_Count = g_Waiting.size();
    const size_t count = std::min(g_Waiting.size(), MaxShown);
    const bool changed = removed != 0 || count != g_Shown.size();
    g_Shown.assign(g_Waiting.begin(), g_Waiting.begin() + count);
    mutexUnlock(&g_Lock);
    // once more when they stop, or they'd stay a bit off
    return changed || was_moving || Notifications_AreMoving();
}

bool Notifications_AreMoving()
{
    return std::any_of(g_Shown.begin(), g_Shown.end(), [](const Entry& entry) { return entry.IsMoving(); });
}

static ImU32 GetColor(OverlayNotificationType type)
{
    switch (type)
    {
    case OverlayNotification_Good:    return Theme::GoodColor;
    case OverlayNotification_Warning: return Theme::BusyColor;
    case OverlayNotification_Error:   return Theme::ErrorColor;
    default:                          return Theme::AccentColor;
    }
}

// not in a window, so that they never take the focus from the menu, and are above its dialogs. always dark, like huds.
// returns the height
static float DrawCard(const LinkNotification& notification, float y)
{
    static constexpr float min_width = 200, max_text_width = 440, dot_radius = 4, dot_width = 20, line_gap = 2;
    static constexpr ImVec2 padding(16, 10);
    ImFont* font = ImGui::GetFont();
    const float title_size = ImGui::GetFontSize(), text_size = Theme::SmallTextSize;
    const ImVec2 title = font->CalcTextSizeA(title_size, FLT_MAX, max_text_width, notification.Title);
    const ImVec2 text = notification.Text[0] != 0 ? font->CalcTextSizeA(text_size, FLT_MAX, max_text_width, notification.Text) : ImVec2();
    const float text_y = title.y + (text.y > 0 ? line_gap : 0);
    // whole pixels at 1080p, or the edges are blurred
    const float half_width = ImCeil((ImMax(ImMax(title.x, text.x), min_width - 2 * padding.x - dot_width) + 2 * padding.x + dot_width) / 4) * 2;
    const float height = ImCeil((text_y + text.y + 2 * padding.y) / 2) * 2, center = ImGui::GetIO().DisplaySize.x / 2;
    const ImVec2 min(center - half_width, y), max(center + half_width, y + height), start = min + padding + ImVec2(dot_width, 0);
    ImDrawList* list = ImGui::GetForegroundDrawList();
    // the border is a larger one behind it. a line on top of the corners would let the color below shine through
    const float border = Theme::GetPixelSize();
    list->AddRectFilled(min, max, Theme::Detail::EdgeColor, Theme::Detail::WindowRadius);
    list->AddRectFilled(min + ImVec2(border, border), max - ImVec2(border, border), Theme::Detail::MenuColor, Theme::Detail::WindowRadius - border);
    // next to the first line, like in the list of plugins
    list->AddCircleFilled(ImVec2(min.x + padding.x + dot_radius, start.y + title_size / 2 + Theme::Detail::LetterOffset), dot_radius, GetColor(notification.Type));
    list->AddText(font, title_size, start, Theme::TextColor, notification.Title, nullptr, max_text_width);
    if (text.y > 0)
        list->AddText(font, text_size, start + ImVec2(0, text_y), Theme::DimColor, notification.Text, nullptr, max_text_width);
    return height;
}

void Notifications_Draw()
{
    static constexpr float gap = 8;
    ImDrawList* list = ImGui::GetForegroundDrawList();
    // each card has its own command, and what others draw isn't in them
    const auto end_command = [&] { if (list->CmdBuffer.back().ElemCount > 0) list->AddDrawCmd(); };
    end_command();
    g_CardsStart = list->IdxBuffer.Size;
    g_Cards.clear();
    const auto round = [](float y) { return ImFloor(y / Theme::GetPixelSize() + 0.5f) * Theme::GetPixelSize(); };
    // quick at first, and then slower and slower
    const auto ease = [](u64 ms, u32 all) { const float left = 1 - ImMin((float)ms / all, 1.0f); return 1 - left * left * left; };
    float y = 16; // like Theme::BeginHud
    for (const Entry& entry : g_Shown)
    {
        // the first picture already shows a bit of it
        const float comes = ease(entry.ComesMs + 16, ComeMs), stays = ease(entry.GetLeftMs(), LeaveMs);
        const float height = DrawCard(entry.What, round(y - MoveBy * (2 - comes - stays)));
        // those below follow while it leaves
        y += (height + gap) * stays;
        end_command();
        g_Cards.push_back({ (unsigned int)list->IdxBuffer.Size, comes * stays });
    }
}

NotificationCards Notifications_GetCards() { return { g_CardsStart, g_Cards.data(), (int)g_Cards.size() }; }

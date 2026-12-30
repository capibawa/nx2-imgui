#define IMGUI_DEFINE_MATH_OPERATORS
#include "notifications.h"
#include "imgui.h"
#include "nx2-imgui/theme/style.h"
#include <algorithm>
#include <atomic>
#include <vector>

static constexpr size_t MaxShown = 3, MaxWaiting = 16; // together with those that are shown
static constexpr u32 UsualMs = 4000, ErrorMs = 8000, MaxMs = 30000;

struct Entry
{
    LinkNotification What;
    u64              ShownMs;
};

static Mutex               g_Lock;
static std::vector<Entry>  g_Waiting; // the first MaxShown are on screen, or will be next. needs the lock
static std::atomic<size_t> g_Count;   // of them

// only for the thread that draws
static std::vector<LinkNotification> g_Shown;
static u64 g_UpdatedAt;

static u32 GetDuration(const LinkNotification& notification)
{
    if (notification.DurationMs != 0)
        return std::min(notification.DurationMs, MaxMs);
    return notification.Type == OverlayNotification_Error ? ErrorMs : UsualMs;
}

Result Notifications_Add(const LinkNotification& notification)
{
    mutexLock(&g_Lock);
    const bool has_room = g_Waiting.size() < MaxWaiting;
    if (has_room)
        g_Waiting.push_back({ notification, 0 });
    g_Count = g_Waiting.size();
    mutexUnlock(&g_Lock);
    return has_room ? 0 : MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
}

bool Notifications_IsEmpty() { return g_Count == 0; }

bool Notifications_Update(u64 now, bool was_shown)
{
    const u64 passed = was_shown ? now - g_UpdatedAt : 0;
    g_UpdatedAt = now;
    if (g_Count == 0 && g_Shown.empty())
        return false;
    mutexLock(&g_Lock);
    for (size_t i = 0; i < g_Shown.size(); i++)
        g_Waiting[i].ShownMs += passed;
    const size_t removed = std::erase_if(g_Waiting, [](const Entry& entry) { return entry.ShownMs >= GetDuration(entry.What); });
    g_Count = g_Waiting.size();
    const size_t count = std::min(g_Waiting.size(), MaxShown);
    const bool changed = removed != 0 || count != g_Shown.size();
    if (changed)
    {
        g_Shown.clear();
        for (size_t i = 0; i < count; i++)
            g_Shown.push_back(g_Waiting[i].What);
    }
    mutexUnlock(&g_Lock);
    return changed;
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
    float y = 16; // like Theme::BeginHud
    for (const LinkNotification& notification : g_Shown)
        y += DrawCard(notification, y) + gap;
}

#define IMGUI_DEFINE_MATH_OPERATORS
#include "notifications.h"
#include "../common/picture.h"
#include "imgui.h"
#include "nx2-imgui/theme/window.h"
#include <algorithm>
#include <atomic>
#include <vector>

static constexpr size_t MaxShown = 3, MaxWaiting = 16; // together with those that are shown
static constexpr u32 UsualMs = 4000, ErrorMs = 8000, MaxMs = 30000;

static constexpr u32 ComeMs = 220, FadeMs = 160;  // part of the time that they are on screen
static constexpr u32 NextMs = 90;                 // until the next one comes, if several are sent at once
// those below move up at the end. they start when it can hardly be seen, or they'd cover it, and take longer than it's there
static constexpr u32 FollowMs = 180, GoneMs = 100, LeaveMs = FadeMs + GoneMs;
static constexpr u64 MaxStepMs = 20;              // so that nobody misses how it comes if the first picture takes long
static constexpr float MoveBy = 10;               // they come from above, and leave that way
static constexpr float BadgeRadius = 18;          // around the icon

struct Entry
{
    LinkNotification What;
    u64              ShownMs;
    u64              ComesMs; // since it's on screen, or is again

    u64  GetLeftMs() const;
    bool IsLeaving() const { return GetLeftMs() < LeaveMs; }
    bool IsMoving() const { return ComesMs < ComeMs || IsLeaving(); }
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
    const u32 usual = notification.Type == OverlayNotification_Error ? ErrorMs : UsualMs;
    return (notification.DurationMs != 0 ? std::min(notification.DurationMs, MaxMs) : usual) + GoneMs;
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
    // only one leaves at a time, or they would slide into each other
    bool is_one_leaving = std::any_of(g_Shown.begin(), g_Shown.end(), [](const Entry& entry) { return entry.IsLeaving(); });
    for (size_t i = 0; i < g_Shown.size(); i++)
    {
        Entry& entry = g_Waiting[i];
        if (entry.IsLeaving() || !is_one_leaving || entry.GetLeftMs() >= LeaveMs + passed)
            entry.ShownMs += passed;
        is_one_leaving |= entry.IsLeaving();
        entry.ComesMs = was_shown ? entry.ComesMs + step : 0;
    }
    const size_t removed = std::erase_if(g_Waiting, [](const Entry& entry) { return entry.ShownMs >= GetDuration(entry.What); });
    g_Count = g_Waiting.size();
    const size_t left = g_Shown.size() - removed;
    const bool has_next = left < std::min(g_Waiting.size(), MaxShown) && (left == 0 || g_Waiting[left - 1].ComesMs >= NextMs);
    const size_t count = left + has_next;
    const bool changed = removed != 0 || has_next;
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

static ImU32 Mix(ImU32 a, ImU32 b, float weight)
{
    return ImGui::ColorConvertFloat4ToU32(ImLerp(ImGui::ColorConvertU32ToFloat4(a), ImGui::ColorConvertU32ToFloat4(b), weight));
}

// so that the color isn't all that tells the types apart
static void DrawIcon(ImDrawList* list, ImVec2 center, OverlayNotificationType type)
{
    static constexpr float width = 2.6f;
    const ImU32 color = GetColor(type);
    list->AddCircleFilled(center, BadgeRadius, Mix(Theme::Detail::PanelColor, color, 0.2f));
    const auto at = [&](float x, float y) { return center + ImVec2(x, y); };
    if (type == OverlayNotification_Good)
    {
        const ImVec2 points[] = { at(-5.6f, 0.4f), at(-1.7f, 4.2f), at(6, -4.2f) };
        list->AddPolyline(points, IM_COUNTOF(points), color, width);
    }
    else if (type == OverlayNotification_Error)
    {
        list->AddLine(at(-4.5f, -4.5f), at(4.5f, 4.5f), color, width);
        list->AddLine(at(-4.5f, 4.5f), at(4.5f, -4.5f), color, width);
    }
    else
    {
        // an i is the other way around
        const float up = type == OverlayNotification_Warning ? 1 : -1;
        list->AddLine(at(0, -6.4f * up), at(0, 1.6f * up), color, width);
        list->AddCircleFilled(at(0, 5.6f * up), 1.7f, color);
    }
}

// not in a window, so that they never take the focus from the menu, and are above its dialogs. always dark, like huds.
// returns the height
static float DrawCard(const LinkNotification& notification, float y)
{
    static constexpr float max_text_width = 440, radius = 16, text_x = 16 + 2 * BadgeRadius + 14, line_gap = 3;
    static constexpr ImVec2 padding(24, 10); // to the right, and above and below the text
    ImFont* font = ImGui::GetFont();
    const float title_size = ImGui::GetFontSize(), text_size = Theme::SmallTextSize;
    const ImVec2 title = font->CalcTextSizeA(title_size, FLT_MAX, max_text_width, notification.Title);
    const ImVec2 text = notification.Text[0] != 0 ? font->CalcTextSizeA(text_size, FLT_MAX, max_text_width, notification.Text) : ImVec2();
    const float text_y = title.y + (text.y > 0 ? line_gap : 0), text_height = text_y + text.y;
    // whole pixels at 1080p, or the edges are blurred
    const float half_width = ImCeil((text_x + ImMax(title.x, text.x) + padding.x) / 4) * 2;
    const float height = ImCeil(ImMax(text_height + 2 * padding.y, 2 * BadgeRadius + 20) / 2) * 2, center = ImGui::GetIO().DisplaySize.x / 2;
    const ImVec2 min(center - half_width, y), max(center + half_width, y + height);
    const ImVec2 start(min.x + text_x, min.y + ImFloor((height - text_height) / 4) * 2);
    ImDrawList* list = ImGui::GetForegroundDrawList();
    Theme::Detail::DrawShadow(list, ImRect(min, max), radius);
    // the border is a larger one behind it. a line on top of the corners would let the color below shine through
    const float border = 2 * Theme::GetPixelSize();
    list->AddRectFilled(min, max, Theme::Detail::EdgeColor, radius);
    list->AddRectFilled(min + ImVec2(border, border), max - ImVec2(border, border), Theme::Detail::PanelColor, radius - border); // a bit lighter than a menu below it
    DrawIcon(list, ImVec2(min.x + 16 + BadgeRadius, min.y + height / 2), notification.Type);
    list->AddText(font, title_size, start, Theme::TextColor, notification.Title, nullptr, max_text_width);
    if (text.y > 0)
        list->AddText(font, text_size, start + ImVec2(0, text_y), Theme::DimColor, notification.Text, nullptr, max_text_width);
    return height;
}

void Notifications_Draw()
{
    static constexpr float gap = 10;
    ImDrawList* list = ImGui::GetForegroundDrawList();
    // each card has its own commands, and what others draw isn't in them
    Picture_Split(list);
    g_CardsStart = list->IdxBuffer.Size;
    g_Cards.clear();
    const auto round = [](float y) { return ImFloor(y / Theme::GetPixelSize() + 0.5f) * Theme::GetPixelSize(); };
    // quick at first, and then slower and slower
    const auto ease_in = [](float t) { return 1 - (1 - t) * (1 - t) * (1 - t); };
    // slow at both ends, or those below would stop all at once
    const auto ease_out = [](float t) { return t * t * (3 - 2 * t); };
    const auto get_part = [](u64 ms, u32 all) { return ImMin((float)ms / all, 1.0f); };
    float y = 16; // like Theme::BeginHud
    for (const Entry& entry : g_Shown)
    {
        // the first picture already shows a bit of it
        const u64 left = entry.GetLeftMs();
        const float comes = ease_in(get_part(entry.ComesMs + 16, ComeMs)), stays = ease_out(get_part(left - std::min<u64>(left, GoneMs), FadeMs));
        const float height = DrawCard(entry.What, round(y - MoveBy * (2 - comes - stays)));
        y += (height + gap) * ease_out(get_part(left, FollowMs));
        Picture_Split(list);
        g_Cards.push_back({ (unsigned int)list->IdxBuffer.Size, comes * stays });
    }
}

NotificationCards Notifications_GetCards() { return { g_CardsStart, g_Cards.data(), (int)g_Cards.size() }; }

// what plugins, mods and apps sent with Overlay_Notify. it waits until it can be seen, and then stays for a few seconds
#pragma once
#include "../common/link.h"

// on any thread. fails if too many are waiting
Result Notifications_Add(const LinkNotification& notification);

// the rest is only for the thread that draws

// no lock, for each round of the main loop
bool   Notifications_IsEmpty();
// removes those that were on screen for long enough, and adds the next ones. was_shown if they were since the last call.
// true if Notifications_Draw would draw something else than before
bool   Notifications_Update(u64 now, bool was_shown);
// one of them comes, goes or makes room, so Notifications_Draw draws something else each time
bool   Notifications_AreMoving();
// below each other at the top of the screen, on top of all windows of the current imgui context
void   Notifications_Draw();

struct NotificationCard
{
    unsigned int IdxEnd; // in the foreground draw list. the first card starts at IdxStart, and nothing else is between them
    float        Opacity;
};
struct NotificationCards
{
    unsigned int            IdxStart;
    const NotificationCard* Cards;
    int                     Count;
};
// of the last call of Notifications_Draw. each card fades as a whole, and imgui can't do that
NotificationCards Notifications_GetCards();

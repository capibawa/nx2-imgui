// what the play log says about the program in front

#include "system.h"
#include "../../check.h"
#include <algorithm>
#include <vector>

static std::vector<PdmPlayEvent> g_Events;
static s32 g_First; // older ones are gone
static Result g_ApmResult;
static u32 g_PerformanceMode;
static Result g_ThemeResult;
static ColorSetId g_Theme;

u64 armGetSystemTick() { return 0; }
u64 armTicksToNs(u64 tick) { return tick; }
void serviceClose(Service*) {}
Result smGetService(Service*, const char*) { return 0; }
Result fakeServiceDispatchOut(Service*, u32, u32* out)
{
    if (g_ApmResult == 0)
        *out = g_PerformanceMode;
    return g_ApmResult;
}
Result fsInitialize() { return 1; }
void fsExit() {}
Result fsdevMountSdmc() { return 1; }
Result fsdevUnmountAll() { return 0; }
Result setsysInitialize() { return 0; }
void setsysExit() {}
Result setsysGetColorSetId(ColorSetId* out)
{
    if (g_ThemeResult == 0)
        *out = g_Theme;
    return g_ThemeResult;
}
Result pmdmntInitialize() { return 1; }
void pmdmntExit() {}
Result pmdmntGetApplicationProcessId(u64*) { return 1; }
Result pmdmntGetProcessId(u64*, u64) { return 1; }
Result pdmqryInitialize() { return 0; }
void pdmqryExit() {}
Result pdmqryGetAvailablePlayEventRange(s32* total, s32* first, s32* last)
{
    *total = (s32)g_Events.size() - g_First;
    *first = g_First;
    *last = (s32)g_Events.size() - 1;
    return 0;
}
Result pdmqryQueryPlayEvent(s32 start, PdmPlayEvent* events, s32 count, s32* out_count)
{
    if (start < g_First)
        return 1;
    *out_count = std::min(count, (s32)g_Events.size() - start);
    std::copy_n(g_Events.begin() + start, *out_count, events);
    return 0;
}

static void Applet(u8 id, u8 type) { g_Events.push_back({ { { id, type }, {} }, PdmPlayEventType_Applet }); }
static void Game(u8 type) { Applet(AppletId_application, type); }
static void HomeMenu(u8 type) { Applet(AppletId_systemAppletMenu, type); }
static void Power(u8 state) { g_Events.push_back({ { {}, { state } }, PdmPlayEventType_PowerStateChange }); }

static void TestHandheld()
{
    bool handheld = false;
    Check(System_IsHandheld(&handheld) == 0 && handheld, "handheld");
    g_PerformanceMode = 1;
    Check(System_IsHandheld(&handheld) == 0 && !handheld, "docked");
    g_ApmResult = 1;
    Check(System_IsHandheld(&handheld) != 0 && !handheld, "it stays docked when that can't be read");
}

static void TestTheme()
{
    bool light = false;
    Check(System_IsLight(&light) == 0 && light, "the console's theme is light");
    g_Theme = ColorSetId_Dark;
    Check(System_IsLight(&light) == 0 && !light, "or dark");
    g_ThemeResult = 1;
    Check(System_IsLight(&light) != 0 && !light, "it stays dark when that can't be read");
}

int main()
{
    TestHandheld();
    TestTheme();
    // from before a restart
    HomeMenu(PdmAppletEventType_InFocus);
    Game(PdmAppletEventType_InFocus);
    Check(System_FindFocus().Game, "the game was in front before");
    Check(!System_FindFocus().Unlocked, "the console could still show the lock screen");
    // more than it can read at once, and the first ones are gone
    for (int i = 0; i < 200; i++)
        HomeMenu(PdmAppletEventType_InFocus);
    g_First = 50;
    Game(PdmAppletEventType_Launch);
    Game(PdmAppletEventType_InFocus);
    Check(System_FindFocus().Game, "a game that was started is in front");
    Check(System_FindFocus().Game, "and stays there");
    Game(PdmAppletEventType_OutOfFocus);
    HomeMenu(PdmAppletEventType_InFocus);
    Check(!System_FindFocus().Game, "the home menu is in front of it");
    const u32 sleeps = System_FindFocus().Sleeps;
    Power(2);
    Power(3);
    HomeMenu(PdmAppletEventType_InFocus);
    Check(!System_FindFocus().Game, "it still is after the console slept");
    Check(System_FindFocus().Unlocked, "and it was unlocked");
    Check(System_FindFocus().Sleeps == sleeps + 1, "it's still known that it slept");
    Game(PdmAppletEventType_InFocus);
    Check(System_FindFocus().Game, "back in the game");
    Power(2);
    Check(!System_FindFocus().Game, "the console went to sleep");
    Power(3);
    Check(!System_FindFocus().Game, "the lock screen is in front");
    Check(!System_FindFocus().Unlocked, "windows outside games know that too");
    Check(System_FindFocus().Sleeps == sleeps + 2, "waking up isn't counted again");
    Power(2);
    Check(System_FindFocus().Sleeps == sleeps + 3, "but going back to sleep on the lock screen is");
    Game(PdmAppletEventType_InFocus);
    Check(System_FindFocus().Game, "unlocked");
    Game(PdmAppletEventType_Exit);
    Check(!System_FindFocus().Game, "the game ended");
    return CheckResult();
}

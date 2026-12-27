// the controllers, as the game reads them
#include "../common/input.h"
#include "nx2-imgui/links.h"
#include "nx2-imgui/overlay.h"
#include "mouse.h"
#include "touch.h"
#include <algorithm>
#include <atomic>
#include <iterator>
#include <utility>

enum { PlayerCount = 8, KindCount = 5, LinkCount = 3 * KindCount };
// games stop reading a controller that is gone, and it could have had a button down
static constexpr u64 MaxAgeNs = 500000000;

#define KINDS(before, after) \
    before "16NpadFullKeyState" after, before "17NpadHandheldState" after, before "16NpadJoyDualState" after, \
    before "16NpadJoyLeftState" after, before "17NpadJoyRightState" after

// the newest first. the sdk has had all three
static constexpr const char* Names[] =
{
    KINDS("_ZN2nn3hid13GetNpadStatesEPNS0_", "EiRKj"),
    KINDS("_ZN2nn3hid6detail13GetNpadStatesEPiPNS0_", "EiRKj"),
    KINDS("_ZN2nn3hid12GetNpadStateEPNS0_", "ERKj"),
};
static_assert(std::size(Names) == LinkCount);

// the game can read them on any thread
struct Controller
{
    std::atomic<u64> Buttons, ReadAt; // a tick
    std::atomic<HidAnalogStickState> StickL, StickR;
};
static Controller g_Controllers[KindCount][PlayerCount + 1];
static std::atomic<bool> g_Blocked;
extern Link g_Links[LinkCount];

static void Filter(int kind, HidNpadCommonState* states, int count, u32 id)
{
    const u32 index = id == HidNpadIdType_Handheld ? PlayerCount : id;
    if (index <= PlayerCount)
    {
        const HidNpadCommonState newest = states[0].attributes & HidNpadAttribute_IsConnected ? states[0] : HidNpadCommonState{};
        Controller& controller = g_Controllers[kind][index];
        controller.Buttons = newest.buttons;
        controller.StickL = newest.analog_stick_l;
        controller.StickR = newest.analog_stick_r;
        controller.ReadAt = armGetSystemTick();
    }
    if (g_Blocked)
        for (HidNpadCommonState* state = states; state < states + count; state++)
        {
            state->buttons = 0;
            state->analog_stick_l = state->analog_stick_r = {};
        }
}

// in all of these it isn't connected if nothing gets written
template <int I> static u64 GetNpadStates(HidNpadCommonState* states, int count, const u32& id)
{
    states->attributes = 0;
    const u64 result = ((decltype(&GetNpadStates<I>))g_Links[I].Original)(states, count, id);
    Filter(I % KindCount, states, count, id);
    return result;
}

template <int I> static u64 GetNpadStatesDetail(int* out_count, HidNpadCommonState* states, int count, const u32& id)
{
    states->attributes = 0;
    const u64 result = ((decltype(&GetNpadStatesDetail<I>))g_Links[I].Original)(out_count, states, count, id);
    Filter(I % KindCount, states, count, id);
    return result;
}

template <int I> static u64 GetNpadState(HidNpadCommonState* state, const u32& id)
{
    state->attributes = 0;
    const u64 result = ((decltype(&GetNpadState<I>))g_Links[I].Original)(state, id);
    Filter(I % KindCount, state, 1, id);
    return result;
}

template <int I> static void* GetReplacement()
{
    if constexpr (I < KindCount)
        return (void*)GetNpadStates<I>;
    else if constexpr (I < 2 * KindCount)
        return (void*)GetNpadStatesDetail<I>;
    else
        return (void*)GetNpadState<I>;
}

Link g_Links[LinkCount];

Result Input_Init()
{
    [&]<int... I>(std::integer_sequence<int, I...>) { ((g_Links[I] = { Names[I], GetReplacement<I>() }), ...); }(std::make_integer_sequence<int, LinkCount>());
    // one of these can call another one, which would hide the buttons from us too
    Links_Replace(g_Links, LinkCount, false);
    Touch_Init();
    Mouse_Init();
    const bool is_found = std::any_of(g_Links, g_Links + LinkCount, [](const Link& link) { return link.Original != nullptr; });
    return is_found ? 0 : MAKERESULT(Module_Libnx, LibnxError_NotFound);
}

InputState Input_Read()
{
    InputState in = {};
    const u64 now = armGetSystemTick();
    for (const auto& kind : g_Controllers)
        for (const Controller& controller : kind)
        {
            const u64 read_at = controller.ReadAt;
            // another thread can have read it since
            if (read_at >= now || armTicksToNs(now - read_at) <= MaxAgeNs)
                Input_Add(in, controller.Buttons, controller.StickL, controller.StickR);
        }
    Touch_Read(in);
    Mouse_Read(in);
    return in;
}

static bool ReadAgain(int link, u32 id)
{
    HidNpadCommonState state;
    int count;
    void* function = g_Links[link].Replacement;
    if (link < KindCount)
        ((decltype(&GetNpadStates<0>))function)(&state, 1, id);
    else if (link < 2 * KindCount)
        ((decltype(&GetNpadStatesDetail<0>))function)(&count, &state, 1, id);
    else
        ((decltype(&GetNpadState<0>))function)(&state, id);
    return (state.attributes & HidNpadAttribute_IsConnected) != 0;
}

bool Input_Refresh()
{
    bool is_connected = false;
    for (int kind = 0; kind < KindCount; kind++)
    {
        int link = kind;
        while (link < LinkCount && g_Links[link].Original == nullptr)
            link += KindCount;
        // only what the game has read before. the sdk stops it if it asks for others
        for (u32 i = 0; i <= PlayerCount && link < LinkCount; i++)
            if (g_Controllers[kind][i].ReadAt != 0)
                is_connected |= ReadAgain(link, i == PlayerCount ? (u32)HidNpadIdType_Handheld : i);
    }
    return is_connected;
}

void Input_Block(bool block)
{
    g_Blocked = block;
    Touch_Block(block);
    Mouse_Block(block);
}

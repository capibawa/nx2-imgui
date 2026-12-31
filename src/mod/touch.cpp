#include "touch.h"
#include "nx2-imgui/links.h"
#include "nx2-imgui/overlay.h"
#include <atomic>
#include <iterator>
#include <stddef.h>
#include <utility>

// what the sdk uses if the game doesn't choose one
static constexpr struct TouchRange { int Width, Height; } DefaultRange = { 1920, 1080 };

#define INITIALIZE_NAME   "_ZN2nn3hid21InitializeTouchScreenEv"
#define GET_STATE_NAME(n) "_ZN2nn3hid19GetTouchScreenStateILm" #n "EEEvPNS0_16TouchScreenStateIXT_EEE"

// how many touches a game wants at most is part of the names
#define FOR_EACH_COUNT(name) \
    name(1), name(2), name(3), name(4), name(5), name(6), name(7), name(8), name(9), name(10), name(11), name(12), name(13), name(14), name(15), name(16)
#define GET_STATES_NAME(n) "_ZN2nn3hid20GetTouchScreenStatesILm" #n "EEEiPNS0_16TouchScreenStateIXT_EEEi"
static constexpr int MaxTouches = 16;
static constexpr const char *StateNames[] = { FOR_EACH_COUNT(GET_STATE_NAME) }, *StatesNames[] = { FOR_EACH_COUNT(GET_STATES_NAME) };
static_assert(std::size(StateNames) == MaxTouches && std::size(StatesNames) == MaxTouches);

enum { Link_Initialize, Link_InitializeRange, Link_GestureStates, Link_State, Link_States = Link_State + MaxTouches, Link_Count = Link_States + MaxTouches };
static Link g_Links[Link_Count];

static std::atomic<TouchRange> g_Range; // empty until the touch screen is on
static std::atomic<bool> g_Blocked;
static void (*g_GetState)(HidTouchScreenState*);

template <typename F> static F* GetOriginal(int link, F*) { return (F*)g_Links[link].Original; }

static void Initialize()
{
    GetOriginal(Link_Initialize, Initialize)();
    g_Range = DefaultRange;
}

static void InitializeRange(int width, int height)
{
    GetOriginal(Link_InitializeRange, InitializeRange)(width, height);
    g_Range = { width, height };
}

static int GetGestureStates(HidGestureState* states, int count)
{
    count = GetOriginal(Link_GestureStates, GetGestureStates)(states, count);
    if (g_Blocked)
        for (HidGestureState* state = states; state < states + count; state++)
        {
            state->type = HidGestureType_Idle;
            state->point_count = 0;
        }
    return count;
}

// N is how many touches there is space for in each state
template <int N> static void HideTouches(void* states, int count)
{
    static constexpr size_t size = offsetof(HidTouchScreenState, touches) + N * sizeof(HidTouchState);
    if (g_Blocked)
        for (int i = 0; i < count; i++)
            ((HidTouchScreenState*)((char*)states + i * size))->count = 0;
}

template <int N> static void GetState(void* state)
{
    GetOriginal(Link_State + N - 1, GetState<N>)(state);
    HideTouches<N>(state, 1);
}

template <int N> static int GetStates(void* states, int count)
{
    count = GetOriginal(Link_States + N - 1, GetStates<N>)(states, count);
    HideTouches<N>(states, count);
    return count;
}

void Touch_Init()
{
    g_Links[Link_Initialize] = { INITIALIZE_NAME, (void*)Initialize };
    g_Links[Link_InitializeRange] = { "_ZN2nn3hid21InitializeTouchScreenEii", (void*)InitializeRange };
    g_Links[Link_GestureStates] = { "_ZN2nn3hid16GetGestureStatesEPNS0_12GestureStateEi", (void*)GetGestureStates };
    [&]<int... I>(std::integer_sequence<int, I...>)
    {
        ((g_Links[Link_State + I] = { StateNames[I], (void*)GetState<I + 1> }), ...);
        ((g_Links[Link_States + I] = { StatesNames[I], (void*)GetStates<I + 1> }), ...);
    }(std::make_integer_sequence<int, MaxTouches>());
    Links_Replace(g_Links, Link_Count, false);
}

void Touch_Start()
{
    static bool was_started;
    if (std::exchange(was_started, true))
        return;
    // the sdk's own ones, so they aren't blocked
    const auto initialize = (void (*)())Links_Find(INITIALIZE_NAME);
    g_GetState = (decltype(g_GetState))Links_Find(GET_STATE_NAME(16));
    if (initialize == nullptr || g_GetState == nullptr)
    {
        g_GetState = nullptr;
        Overlay_Log("the menu can't use touch, because the game's sdk doesn't support it");
    }
    // again would change the range of a game that chose one
    else if (g_Range.load().Width == 0)
    {
        initialize();
        g_Range = DefaultRange;
    }
}

void Touch_Read(InputState& in)
{
    // the sdk stops the game if the touch screen is off
    const TouchRange range = g_Range;
    if (g_GetState == nullptr || range.Width == 0)
        return;
    HidTouchScreenState state;
    g_GetState(&state);
    if (state.count <= 0)
        return;
    in.Touching = true;
    in.TouchX = state.touches[0].x * 1280.0f / range.Width;
    in.TouchY = state.touches[0].y * 720.0f / range.Height;
}

void Touch_Block(bool block) { g_Blocked = block; }

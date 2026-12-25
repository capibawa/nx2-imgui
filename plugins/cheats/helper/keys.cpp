#include "keys.h"
#include <initializer_list>

static constexpr u64 HidMemorySize = 0x40000;

// the system writes them into memory that the game's sdk has mapped
static const HidSharedMemory* FindHidMemory()
{
    static u64 found; // the last time
    MemoryInfo info;
    u32 page;
    for (u64 address = found; R_SUCCEEDED(svcQueryMemory(&info, &page, address)) && info.addr + info.size > address; address = info.addr + info.size)
        if (info.type == MemType_SharedMem && info.size == HidMemorySize && info.perm == Perm_R)
        {
            found = info.addr;
            return (const HidSharedMemory*)found;
        }
    found = 0;
    return nullptr;
}

static u64 ReadButtons(const HidNpadCommonLifo& lifo)
{
    const u64 newest = __atomic_load_n(&lifo.header.tail, __ATOMIC_ACQUIRE);
    if (__atomic_load_n(&lifo.header.count, __ATOMIC_ACQUIRE) == 0 || newest >= sizeof(lifo.storage) / sizeof(lifo.storage[0]))
        return 0;
    const HidNpadCommonState& state = lifo.storage[newest].state;
    return (state.attributes & HidNpadAttribute_IsConnected) != 0 ? state.buttons : 0;
}

u64 Keys_Read()
{
    const HidSharedMemory* hid = FindHidMemory();
    if (hid == nullptr)
        return 0;
    u64 buttons = 0;
    for (const int index : { 0, 8 }) // the first player, and handheld
    {
        const HidNpadInternalState& pad = hid->npad.entries[index].internal_state;
        // the game only gets the kinds of controllers that it asked for
        for (const HidNpadCommonLifo* lifo : { &pad.full_key_lifo, &pad.handheld_lifo, &pad.joy_dual_lifo, &pad.joy_left_lifo, &pad.joy_right_lifo })
            buttons |= ReadButtons(*lifo);
    }
    return buttons;
}

// finds the buttons in the memory of a fake game

#include "../../check.h"
#include "helper/keys.h"

alignas(0x1000) static u8 g_Memory[0x40000], g_Others[2][0x40000];
static u32 g_Type = MemType_SharedMem;

Result svcQueryMemory(MemoryInfo* out, u32*, u64 address)
{
    // like the others that a game shares with the system
    const MemoryInfo regions[] =
    {
        { (u64)g_Others[0], 0x1000, MemType_SharedMem, 0, Perm_R },
        { (u64)g_Others[1], sizeof(g_Others[1]), MemType_SharedMem, 0, Perm_Rw },
        { (u64)g_Memory, sizeof(g_Memory), g_Type, 0, Perm_R },
    };
    u64 next = 0;
    for (const MemoryInfo& region : regions)
    {
        if (address - region.addr < region.size)
        {
            *out = region;
            return 0;
        }
        if (region.addr > address && (next == 0 || region.addr < next))
            next = region.addr;
    }
    *out = { address, next - address, 0, 0, 0 };
    return 0;
}

static void Add(HidNpadCommonLifo* lifo, u64 buttons, u32 attributes)
{
    lifo->header.tail = (lifo->header.tail + 1) % 17;
    lifo->header.count = 16;
    lifo->storage[lifo->header.tail].state = { .buttons = buttons, .attributes = attributes };
}

int main()
{
    HidSharedMemory* hid = (HidSharedMemory*)g_Memory;
    Check(Keys_Read() == 0, "there are none without a controller");
    HidNpadInternalState& first = hid->npad.entries[0].internal_state;
    HidNpadInternalState& second = hid->npad.entries[1].internal_state;
    HidNpadInternalState& handheld = hid->npad.entries[8].internal_state;
    Add(&first.full_key_lifo, HidNpadButton_A, HidNpadAttribute_IsConnected);
    Add(&second.full_key_lifo, HidNpadButton_X, HidNpadAttribute_IsConnected);
    Check(Keys_Read() == HidNpadButton_A, "it reads those of the first player");
    for (int i = 0; i < 20; i++)
        Add(&first.full_key_lifo, HidNpadButton_B, HidNpadAttribute_IsConnected);
    Add(&handheld.handheld_lifo, HidNpadButton_L, HidNpadAttribute_IsConnected);
    Check(Keys_Read() == (HidNpadButton_B | HidNpadButton_L), "the newest ones, and in handheld mode");
    Add(&first.full_key_lifo, HidNpadButton_B, 0);
    Check(Keys_Read() == HidNpadButton_L, "but not of a controller that is gone");
    g_Type = 0;
    Check(Keys_Read() == 0, "a game that doesn't use controllers yet has none");
    return CheckResult();
}

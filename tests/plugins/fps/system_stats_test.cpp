// runs the threads that read the cpu, the gpu, the temperatures and the battery with a fake console

#include "system_stats.h"
#include "../../check.h"
#include <algorithm>
#include <initializer_list>
#include <string.h>
#include <string>

struct Stop {};

static u64         g_Ms = 1000, g_EndMs;
static ThreadFunc  g_Threads[3]; // cpu, gpu, sensors
static int         g_ThreadCount;
static bool        g_HudShown = true;
static bool        g_WantGpu = true, g_WantSensors = true;
static u32         g_WantCores;

static constexpr int HomeCore = 7;
static u64         g_AllowedCores = 0xFF, g_AllowedPriorities = ~0ull;
static u64         g_IdleNs[8];
static u32         g_CoreLoad[8];
static int         g_Core = HomeCore, g_Moves, g_Priority, g_BrokenCore = -1;
static bool        g_IsLate; // it isn't on the new core yet

static Result      g_DriverResult, g_TempResult, g_BoardResult, g_ChargeResult, g_InfoResult;
static u32         g_NvError, g_Load = 500;
static int         g_LoadReads, g_Opens, g_SensorReads, g_OpenSessions;
static std::string g_Service, g_Device;
static float       g_Temp;
static u32         g_Charge = 78, g_BatteryMilliCelsius = 36800;
static PsmChargerType g_Charger;

u64 armGetSystemTick() { return g_Ms * 1000000; }
u64 armTicksToNs(u64 tick) { return tick; }
Result threadCreate(Thread*, ThreadFunc entry, void*, void*, size_t, int, int) { g_Threads[g_ThreadCount++] = entry; return 0; }
Result threadStart(Thread*) { return 0; }
Result svcSetThreadPriority(Handle thread, u32 priority) { g_Priority = priority; return thread == CUR_THREAD_HANDLE ? 0 : 1; }
Result svcSetThreadCoreMask(Handle thread, s32 core, u32 mask)
{
    if (core == -2)
        mask = 1 << (core = HomeCore);
    if (thread != CUR_THREAD_HANDLE || mask != 1u << core || (mask & ~g_AllowedCores) != 0)
        return 1;
    g_Core = core;
    g_Moves++;
    g_IsLate = true;
    return 0;
}
Result svcGetInfo(u64* out, u32 id, Handle handle, u64 sub_id)
{
    if (id == InfoType_IdleTickCount)
    {
        *out = g_IdleNs[g_Core];
        return handle != INVALID_HANDLE || (int)sub_id != g_Core || g_IsLate || g_Core == g_BrokenCore ? 55 : 0;
    }
    *out = id == InfoType_CoreMask ? g_AllowedCores : g_AllowedPriorities;
    return handle == CUR_PROCESS_HANDLE ? 0 : 1;
}
Result threadClose(Thread*) { return 0; }

Result smGetService(Service*, const char* name) { g_Opens++; g_Service = name; return g_DriverResult; }
void serviceClose(Service*) {}
Result tmemCreate(TransferMemory* t, size_t, u32) { t->handle = 7; return 0; }
Result tmemClose(TransferMemory*) { return 0; }
Result serviceDispatchImpl(Service*, u32 id, const void* in, size_t, void* out, size_t, ServiceDispatchParams params)
{
    *(u32*)out = 0;
    if (id == 3)
        return *(const u32*)in == 0x40000 && params.in_num_handles == 2 && params.in_handles[1] == 7 ? 0 : 1;
    const u32* request = (const u32*)in;
    if (id != 1 || request[0] != 5 || request[1] != 0x80044715 || params.buffers[1].size != 4)
        return 1;
    g_LoadReads++;
    *(u32*)out = g_NvError;
    *(u32*)params.buffers[1].ptr = g_Load;
    return 0;
}
Result fakeServiceDispatchOut(Service*, u32 id, void* out, ServiceDispatchParams params)
{
    g_Device.assign((const char*)params.buffers[0].ptr, params.buffers[0].size);
    ((u32*)out)[0] = 5;
    ((u32*)out)[1] = 0;
    return id != 0;
}

Result tsInitialize() { return 0; }
Result tsOpenSession(TsSession*, u32 code)
{
    if (code == TsDeviceCode_LocationInternal && g_BoardResult != 0)
        return g_BoardResult;
    g_OpenSessions++;
    g_SensorReads++;
    g_Temp = code == TsDeviceCode_LocationExternal ? 61.4f : 53.6f;
    return 0;
}
Result tsSessionGetTemperature(TsSession*, float* out) { *out = g_Temp; return g_TempResult; }
void tsSessionClose(TsSession*) { g_OpenSessions--; }
Result psmInitialize() { return 0; }
Result psmGetBatteryChargePercentage(u32* out) { *out = g_Charge; return g_ChargeResult; }
Result psmGetChargerType(PsmChargerType* out) { *out = g_Charger; return 0; }
Result psmGetBatteryChargeInfoFields(PsmBatteryChargeInfoFields* out) { out->temperature_celcius = g_BatteryMilliCelsius; return g_InfoResult; }

// the hud asks twice a second
void svcSleepThread(s64 ns)
{
    g_IsLate = false;
    for (const u64 end = g_Ms + ns / 1000000; g_Ms < end;)
    {
        for (int core = 0; core < 8; core++)
            g_IdleNs[core] += 10000 * (100 - g_CoreLoad[core]);
        if (++g_Ms % 500 == 0 && g_HudShown)
            System_Get(g_WantCores, g_WantGpu, g_WantSensors);
    }
    if (g_Ms >= g_EndMs)
        throw Stop();
}

enum { Thread_Cpu, Thread_Gpu, Thread_Sensors };

// false if the thread ended
static bool Run(int thread, u64 ms)
{
    g_EndMs = g_Ms + ms;
    if (g_HudShown)
        System_Get(g_WantCores, g_WantGpu, g_WantSensors);
    try { g_Threads[thread](nullptr); }
    catch (const Stop&) { return true; }
    return false;
}
static SystemStats Peek() { return System_Get(0, false, false); }

static void TestSensors()
{
    Check(Peek().ChipTemp == UnknownStat && Peek().BatteryCharge == UnknownStat, "nothing is known at the start");
    Run(Thread_Sensors, 3000);
    SystemStats stats = Peek();
    Check(stats.ChipTemp == 61 && stats.BoardTemp == 54 && stats.BatteryTemp == 37, "temperatures are rounded");
    Check(stats.BatteryCharge == 78 && !stats.Charging && g_OpenSessions == 0, "the battery is read, and nothing stays open");
    g_Charger = PsmChargerType_EnoughPower;
    g_BatteryMilliCelsius = 4000000000;
    Run(Thread_Sensors, 3000);
    stats = Peek();
    Check(stats.Charging && stats.BatteryTemp == UnknownStat && stats.BatteryCharge == 78, "an impossible temperature is unknown");
    g_TempResult = 123;
    g_InfoResult = 45;
    Run(Thread_Sensors, 3000);
    stats = Peek();
    Check(stats.ChipTemp == UnknownStat && stats.TempError == 123 && stats.BatteryError == 45 && stats.BatteryCharge == 78 && g_OpenSessions == 0,
        "an error only affects what can't be read");

    g_TempResult = g_InfoResult = 0;
    g_BatteryMilliCelsius = 36800;
    g_BoardResult = 67;
    g_ChargeResult = 89;
    Run(Thread_Sensors, 3000);
    stats = Peek();
    Check(stats.ChipTemp == 61 && stats.BoardTemp == UnknownStat && stats.TempError == 67 && stats.BatteryTemp == 37 && stats.BatteryCharge == UnknownStat && stats.BatteryError == 89 && g_OpenSessions == 0,
        "also between those that are read in the same way");
    g_BoardResult = g_ChargeResult = 0;
    Run(Thread_Sensors, 3000);

    g_HudShown = false;
    Run(Thread_Sensors, 5000);
    const int reads = g_SensorReads;
    Run(Thread_Sensors, 5000);
    Check(g_SensorReads == reads, "nothing is read while the hud is off");
    Check(Peek().BatteryCharge == 78, "and the last values are there when it comes back");
    g_HudShown = true;
}

static void TestGpu()
{
    g_WantGpu = false;
    Run(Thread_Gpu, 5000);
    Check(g_Opens == 0, "without the gpu load, its driver isn't opened");
    g_WantGpu = true;
    Run(Thread_Gpu, 3000);
    Check(Peek().GpuLoad == 50 && g_Service == "nvdrv:t" && g_Device == "/dev/nvhost-ctrl-gpu", "the load is in percent");
    g_HudShown = false;
    Run(Thread_Gpu, 5000);
    Check(Peek().GpuLoad == 50, "it's still there when the hud comes back");
    g_HudShown = true;
    g_NvError = 8;
    const int reads = g_LoadReads;
    Run(Thread_Gpu, 5000);
    Check(Peek().GpuLoad == UnknownStat && Peek().GpuError != 0 && g_LoadReads - reads <= 6, "after an error it's unknown, and tried again less often");
    g_NvError = 0;
    g_Load = 1000;
    Run(Thread_Gpu, 3000);
    Check(Peek().GpuLoad == 100 && Peek().GpuError == 0, "it comes back");
    g_DriverResult = 99;
    Check(!Run(Thread_Gpu, 5000) && Peek().GpuError == 99, "without the driver, it's not asked for again");
}

static bool HasLoads(std::initializer_list<int> loads)
{
    const SystemStats stats = System_Get(g_WantCores, false, false);
    return stats.CoreCount == (int)loads.size() && std::equal(loads.begin(), loads.end(), stats.CoreLoad);
}

static void TestCpu()
{
    Run(Thread_Cpu, 5000);
    Check(g_Moves == 0 && Peek().CoreCount == 0, "without the cpu load, the thread stays where it is");
    const u32 loads[] = { 0, 100, 50, 25, 75, 10, 90, 90 };
    std::copy_n(loads, 8, g_CoreLoad);
    g_WantCores = 0x3F;
    Run(Thread_Cpu, 3000);
    Check(HasLoads({ 0, 100, 50, 25, 75, 10 }) && Peek().CpuError == 0, "the load of the game's cores is in percent");
    Check(g_Core == HomeCore && g_Priority == 27, "in between it leaves the game alone, but goes before the game's threads for a moment");
    g_CoreLoad[0] = 80;
    Run(Thread_Cpu, 3000);
    Check(HasLoads({ 80, 100, 50, 25, 75, 10 }), "it's about the last moment, not since the start");
    g_WantCores = 0b101;
    Check(HasLoads({ 80, 50 }), "a game that uses fewer cores only shows those");
    g_WantCores = 0x3F;
    Run(Thread_Cpu, 1200);

    g_HudShown = false;
    Run(Thread_Cpu, 5000);
    const int moves = g_Moves;
    g_CoreLoad[0] = 0;
    Run(Thread_Cpu, 60000);
    Check(g_Moves == moves && HasLoads({ 80, 100, 50, 25, 75, 10 }), "nothing is measured while the hud is off, and the last values are there when it comes back");
    g_HudShown = true;
    g_CoreLoad[0] = 40;
    Run(Thread_Cpu, 1200);
    Check(HasLoads({ 40, 100, 50, 25, 75, 10 }), "the time without the hud isn't in the new ones");

    g_BrokenCore = 1;
    Run(Thread_Cpu, 3000);
    Check(HasLoads({ 40, 50, 25, 75, 10 }) && Peek().CpuError == 55, "a core that can't be read is left out");
    g_BrokenCore = -1;
    Run(Thread_Cpu, 3000);
    Check(HasLoads({ 40, 100, 50, 25, 75, 10 }) && Peek().CpuError == 0, "until it can");

    g_EndMs = UINT64_MAX;
    svcSleepThread(1500000000);
    Check(HasLoads({ 40, 100, 50, 25, 75, 10 }), "the thread can be a bit late");
    svcSleepThread(1000000000);
    Check(HasLoads({}) && System_Get(g_WantCores, false, false).CpuError != 0, "but if it's stuck, old loads aren't shown as new ones");
    Run(Thread_Cpu, 1200);
    Check(HasLoads({ 40, 100, 50, 25, 75, 10 }), "until it goes on");

    g_AllowedPriorities = 1ull << 30 | 1ull << 0x2C;
    Run(Thread_Cpu, 1000);
    Check(g_Priority == 30, "it uses the closest priority that it may have");
    g_AllowedCores = 1 << HomeCore;
    const int moves_before = g_Moves;
    Run(Thread_Cpu, 3000);
    Check(HasLoads({}) && Peek().CpuError != 0 && g_Core == HomeCore && g_Moves - moves_before <= 7, "with a version of kaihen that only allows one core, there's no load");
}

int main()
{
    System_Start();
    TestCpu();
    TestSensors();
    TestGpu();
    return CheckResult();
}

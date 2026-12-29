#include "system_stats.h"
#include "clock.h"
#include <algorithm>
#include <atomic>
#include <math.h>
#include <string.h>

static constexpr u64 IdleMs = 2000; // without a call, the hud is off
static constexpr u64 CpuIntervalMs = 500; // as often as the hud is drawn
static constexpr u64 CpuLateMs = 2000;    // then the thread is stuck, for example on a core that's always busy
static constexpr u64 GpuIntervalMs = 50, SensorIntervalMs = 1000, IdleIntervalMs = 250, RetryMs = 1000;
static constexpr int GpuSampleCount = 10;
static constexpr size_t StackSize = 0x4000;
static constexpr int    Priority = 0x2C;
// games have 28 to 59, a lower number goes first. behind them, a core that is always busy would never be measured
static constexpr int    CpuPriority = 27;

// the gpu has its own thread, so that the others still work if its driver doesn't answer
struct Worker
{
    Thread           Handle;
    std::atomic<u64> WantedAt;
    bool IsIdle() const;
};
static Worker g_Cpu, g_Gpu, g_Sensors;

// while the hud is off the last values stay, or it would be smaller for a moment when it comes back
static std::atomic<u32>    g_Cores; // that are wanted
static std::atomic<u64>    g_CoresReadAt;
static std::atomic<int>    g_CoreLoads[8] = { UnknownStat, UnknownStat, UnknownStat, UnknownStat, UnknownStat, UnknownStat, UnknownStat, UnknownStat };
static std::atomic<int>    g_GpuLoad = UnknownStat;
static std::atomic<int>    g_ChipTemp = UnknownStat, g_BoardTemp = UnknownStat, g_BatteryTemp = UnknownStat, g_BatteryCharge = UnknownStat;
static std::atomic<bool>   g_Charging;
static std::atomic<Result> g_CpuError, g_GpuError, g_TempError, g_BatteryError;

static void SleepMs(u64 ms) { svcSleepThread(ms * 1000000); }

bool Worker::IsIdle() const
{
    const u64 wanted_at = WantedAt;
    return wanted_at == 0 || NowMs() > wanted_at + IdleMs;
}

// ---- cpu

struct CoreTime
{
    u64 Idle, Now; // 0 before the first time
};

// the kernel only tells how long a core did nothing to a thread on it
static Result ReadCore(int core, CoreTime* out)
{
    Result rc = svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 1u << core);
    if (R_FAILED(rc))
        return rc;
    // the move can take a moment
    for (int attempt = 0; attempt < 5 && R_FAILED(rc = svcGetInfo(&out->Idle, InfoType_IdleTickCount, INVALID_HANDLE, core)); attempt++)
        SleepMs(1);
    if (R_SUCCEEDED(rc))
        out->Now = armGetSystemTick();
    return rc;
}

static int GetLoad(const CoreTime& last, const CoreTime& time)
{
    const u64 passed = time.Now - last.Now, idle = std::min(time.Idle - last.Idle, passed);
    return (int)(((passed - idle) * 100 + passed / 2) / passed);
}

static void RunCpu(void*)
{
    u64 allowed = 0, priorities = 0;
    Result rc = svcGetInfo(&allowed, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0);
    if (R_SUCCEEDED(rc))
        rc = svcGetInfo(&priorities, InfoType_PriorityMask, CUR_PROCESS_HANDLE, 0);
    // or the closest that kaihen allows
    int priority = CpuPriority;
    while (priority < Priority && (priorities >> priority & 1) == 0)
        priority++;
    if (R_SUCCEEDED(rc))
        rc = svcSetThreadPriority(CUR_THREAD_HANDLE, priority);
    if (R_FAILED(rc))
    {
        g_CpuError = rc;
        return;
    }
    CoreTime last[8] = {};
    while (true)
    {
        if (g_Cpu.IsIdle())
        {
            std::fill_n(last, 8, CoreTime());
            SleepMs(IdleIntervalMs);
            continue;
        }
        const u32 cores = g_Cores;
        const bool is_allowed = (cores & ~allowed) == 0;
        rc = is_allowed ? 0 : MAKERESULT(Module_Libnx, LibnxError_NotFound);
        for (int core = 0; core < 8; core++)
        {
            CoreTime time = {};
            if (is_allowed && (cores >> core & 1) != 0)
                if (const Result core_rc = ReadCore(core, &time); R_FAILED(core_rc))
                    rc = core_rc;
            if (time.Now == 0)
                g_CoreLoads[core] = UnknownStat;
            else if (last[core].Now != 0 && time.Now > last[core].Now)
                g_CoreLoads[core] = GetLoad(last[core], time);
            last[core] = time;
        }
        g_CpuError = rc;
        g_CoresReadAt = NowMs();
        // back to the plugin's own core, so that waking up doesn't disturb the game
        svcSetThreadCoreMask(CUR_THREAD_HANDLE, -2, 0);
        SleepMs(CpuIntervalMs);
    }
}

// ---- gpu

// libounce opens the driver in another way, which needs a program with a window
struct GpuDriver
{
    Service        Driver;
    TransferMemory Memory;
    u32            Device;

    Result Open();
    Result ReadLoad(u32* per_mille);
};

enum { NvCommand_Open = 0, NvCommand_Ioctl = 1, NvCommand_Initialize = 3 };
static constexpr u32 IoctlGetGpuLoad = 0x80044715; // NVGPU_GPU_IOCTL_PMU_GET_GPU_LOAD
static constexpr u32 DriverMemorySize = 0x40000;

static Result GetResult(Result rc, u32 nv_error)
{
    return R_FAILED(rc) || nv_error == 0 ? rc : MAKERESULT(Module_LibnxNvidia, nv_error & 0x1FFF);
}

Result GpuDriver::Open()
{
    // the switch 2 doesn't have all of the switch 1's names, and asking for a missing one waits forever
    Result rc = smGetService(&Driver, "nvdrv:t");
    if (R_FAILED(rc))
        return rc;
    rc = tmemCreate(&Memory, DriverMemorySize, Perm_None);
    if (R_FAILED(rc))
    {
        serviceClose(&Driver);
        return rc;
    }
    u32 error = 0;
    rc = serviceDispatchInOut(&Driver, NvCommand_Initialize, DriverMemorySize, error,
        .in_num_handles = 2, .in_handles = { CUR_PROCESS_HANDLE, Memory.handle });
    rc = GetResult(rc, error);
    if (R_SUCCEEDED(rc))
    {
        static constexpr char path[] = "/dev/nvhost-ctrl-gpu";
        struct { u32 Device, Error; } out = {};
        rc = serviceDispatchOut(&Driver, NvCommand_Open, out,
            .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In }, .buffers = { { path, strlen(path) } });
        rc = GetResult(rc, out.Error);
        Device = out.Device;
    }
    if (R_FAILED(rc))
    {
        serviceClose(&Driver);
        tmemClose(&Memory);
    }
    return rc;
}

Result GpuDriver::ReadLoad(u32* per_mille)
{
    const struct { u32 Device, Request; } in = { Device, IoctlGetGpuLoad };
    u32 error = 0;
    const Result rc = serviceDispatchInOut(&Driver, NvCommand_Ioctl, in, error,
        .buffer_attrs = { SfBufferAttr_HipcAutoSelect | SfBufferAttr_In, SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out },
        .buffers = { {}, { per_mille, sizeof(*per_mille) } });
    return GetResult(rc, error);
}

static void RunGpu(void*)
{
    static GpuDriver driver;
    bool open = false;
    u32 sum = 0;
    int count = 0;
    while (true)
    {
        if (g_Gpu.IsIdle())
        {
            sum = count = 0;
            SleepMs(IdleIntervalMs);
            continue;
        }
        if (!open)
        {
            const Result rc = g_GpuError = driver.Open();
            // it won't be different later
            if (R_FAILED(rc))
                return;
            open = true;
        }
        u32 load = 0;
        const Result rc = g_GpuError = driver.ReadLoad(&load);
        if (R_FAILED(rc))
        {
            g_GpuLoad = UnknownStat;
            sum = count = 0;
            SleepMs(RetryMs);
            continue;
        }
        // it's only about the last moment, so it jumps a lot
        sum += load;
        if (++count == GpuSampleCount)
        {
            g_GpuLoad = (int)(sum / count + 5) / 10;
            sum = count = 0;
        }
        SleepMs(GpuIntervalMs);
    }
}

// ---- temperatures and battery

static int ToCelsius(float value) { return value > -40 && value < 150 ? (int)lroundf(value) : UnknownStat; }

static int ReadTemp(TsDeviceCode place)
{
    TsSession session;
    Result rc = tsOpenSession(&session, place);
    float value = 0;
    if (R_SUCCEEDED(rc))
    {
        rc = tsSessionGetTemperature(&session, &value);
        tsSessionClose(&session);
    }
    if (R_FAILED(rc))
        g_TempError = rc;
    return R_SUCCEEDED(rc) ? ToCelsius(value) : UnknownStat;
}

static void ReadBattery()
{
    u32 charge = 0;
    PsmChargerType charger = PsmChargerType_Unconnected;
    PsmBatteryChargeInfoFields fields = {};
    const Result charge_rc = psmGetBatteryChargePercentage(&charge);
    // the one in the fields says that there is none while charging
    const Result charger_rc = psmGetChargerType(&charger);
    const Result fields_rc = psmGetBatteryChargeInfoFields(&fields);
    g_BatteryCharge = R_SUCCEEDED(charge_rc) && charge <= 100 ? (int)charge : UnknownStat;
    g_Charging = R_SUCCEEDED(charger_rc) && charger != PsmChargerType_Unconnected;
    g_BatteryTemp = R_SUCCEEDED(fields_rc) ? ToCelsius((s32)fields.temperature_celcius / 1000.0f) : UnknownStat;
    g_BatteryError = R_FAILED(charge_rc) ? charge_rc : R_FAILED(charger_rc) ? charger_rc : fields_rc;
}

static void RunSensors(void*)
{
    bool open = false, has_temp = false, has_battery = false;
    while (true)
    {
        if (g_Sensors.IsIdle())
        {
            SleepMs(IdleIntervalMs);
            continue;
        }
        if (!open)
        {
            has_temp = R_SUCCEEDED(g_TempError = tsInitialize());
            has_battery = R_SUCCEEDED(g_BatteryError = psmInitialize());
            open = true;
        }
        if (has_temp)
        {
            g_ChipTemp = ReadTemp(TsDeviceCode_LocationExternal);
            g_BoardTemp = ReadTemp(TsDeviceCode_LocationInternal);
        }
        if (has_battery)
            ReadBattery();
        SleepMs(SensorIntervalMs);
    }
}

// ----

static Result Start(Worker& worker, ThreadFunc run)
{
    Result rc = threadCreate(&worker.Handle, run, nullptr, nullptr, StackSize, Priority, -2);
    if (R_FAILED(rc))
        return rc;
    rc = threadStart(&worker.Handle);
    if (R_FAILED(rc))
        threadClose(&worker.Handle);
    return rc;
}

void System_Start()
{
    // the threads may have an error of their own already
    if (const Result rc = Start(g_Cpu, RunCpu); R_FAILED(rc))
        g_CpuError = rc;
    if (const Result rc = Start(g_Gpu, RunGpu); R_FAILED(rc))
        g_GpuError = rc;
    if (const Result rc = Start(g_Sensors, RunSensors); R_FAILED(rc))
        g_TempError = g_BatteryError = rc;
}

SystemStats System_Get(u32 cores, bool gpu, bool sensors)
{
    static u64 cpu_since; // without a pause
    if (cores != 0)
    {
        if (g_Cpu.IsIdle())
            cpu_since = NowMs();
        g_Cores = cores;
        g_Cpu.WantedAt = NowMs();
    }
    if (gpu)
        g_Gpu.WantedAt = NowMs();
    if (sensors)
        g_Sensors.WantedAt = NowMs();
    SystemStats stats = { g_GpuLoad, g_ChipTemp, g_BoardTemp, g_BatteryTemp, g_BatteryCharge, g_Charging, 0, {}, g_CpuError, g_GpuError, g_TempError, g_BatteryError };
    if (cores != 0 && R_SUCCEEDED(stats.CpuError) && NowMs() > std::max(g_CoresReadAt.load(), cpu_since) + CpuLateMs)
    {
        stats.CpuError = KERNELRESULT(TimedOut);
        return stats;
    }
    for (int core = 0; core < 8; core++)
        if (const int load = g_CoreLoads[core]; (cores >> core & 1) != 0 && load != UnknownStat)
            stats.CoreLoad[stats.CoreCount++] = (u8)load;
    return stats;
}

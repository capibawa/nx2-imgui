#include "log_file.h"
#include "../common/draw.h"
#include "../common/thread.h"
#include "files.h"
#include "log.h"
#include "nx2-imgui/mod.h"
#include "nx2-imgui/overlay.h"
#include "stb_sprintf.h"

// often, as the lines before a crash matter most
static constexpr s64    IntervalNs = 20000000, RetryNs = 1000000000;
static constexpr size_t MaxLineSize = sizeof(LogLine::Text) + 32; // with the time

alignas(16) static u8 g_Stack[0x4000];
static char   g_Text[0x4000]; // not written yet
static size_t g_Size;
static u64    g_Position;
static bool   g_IsNew;
static Result g_LastError; // or it would fill the log

static Result WriteLines(const Path& path)
{
    if (!g_IsNew)
        if (const Result rc = Files_Delete(path); R_FAILED(rc))
            return rc;
    g_IsNew = true;
    while (true)
    {
        LogLine line;
        while (g_Size <= sizeof(g_Text) - MaxLineSize && Log_Read(g_Position, line))
            g_Size += stbsp_snprintf(g_Text + g_Size, MaxLineSize, "%8.2f %s\n", line.Ns / 1e9, line.Text);
        if (g_Size == 0)
            return 0;
        if (const Result rc = Mod_AppendFile(path.Text, g_Text, g_Size); R_FAILED(rc))
            return rc;
        g_Size = 0;
    }
}

static void Run(void*)
{
    const Path path({ "/logs/", g_Overlay.Info.Name, ".log" });
    while (true)
    {
        // it fails while the ftp server sends the file, for example
        const Result rc = WriteLines(path);
        if (rc != g_LastError)
            Files_Check(rc, "write", path);
        g_LastError = rc;
        svcSleepThread(R_SUCCEEDED(rc) ? IntervalNs : RetryNs);
    }
}

void LogFile_Start()
{
    const Result rc = StartIdleThread(Run, g_Stack + sizeof(g_Stack));
    if (R_FAILED(rc))
        Overlay_Log("can't start the thread that writes the log: 0x%x", rc);
}

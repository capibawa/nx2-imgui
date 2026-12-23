#pragma once
#include <stdio.h>

inline int g_Failures;

inline void Check(bool ok, const char* name)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", name);
    g_Failures += !ok;
}

// for main to return
inline int CheckResult()
{
    printf("%d failed\n", g_Failures);
    return g_Failures != 0;
}

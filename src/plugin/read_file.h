#pragma once
#include <errno.h>
#include <stdio.h>
#include <string>

// adds all of it to out. returns 0 or an errno, which is ENOENT if there's no such file
inline int ReadFile(const std::string& path, std::string* out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (f == nullptr)
        return errno;
    char part[0x1000];
    while (const size_t size = fread(part, 1, sizeof(part), f))
        out->append(part, size);
    const bool ok = ferror(f) == 0;
    fclose(f);
    return ok ? 0 : EIO;
}

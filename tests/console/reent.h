// the part of newlib's reent.h that the heap needs
#pragma once
#include <stddef.h>

struct _reent
{
    int _errno;
};
extern "C" void* _sbrk_r(_reent* reent, ptrdiff_t change);

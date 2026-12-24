// what a module needs that has no other startup code. main runs before the game's.
// newlib is for the thread that draws the windows, no other may use it: nothing here has locks
#include <errno.h>
#include <reent.h>
#include <stdlib.h>
#include <string>
#include <string.h>
#include <switch.h>

static constexpr size_t HeapSize = 0x400000;

int main();
using Constructor = void();

// kaihen writes a crash report
[[noreturn]] static void Break(BreakReason reason, const char* text)
{
    svcBreak(reason, (uintptr_t)text, strlen(text));
    __builtin_trap();
}

extern "C"
{
    // the game's loader wants room for its own data about this file
    __attribute__((aligned(16))) u8 g_ModuleObject[0x400];
    extern __attribute__((visibility("hidden"))) Constructor* const __init_array_start[];
    extern __attribute__((visibility("hidden"))) Constructor* const __init_array_end[];

    void ModuleInit()
    {
        for (Constructor* const* constructor = __init_array_start; constructor < __init_array_end; constructor++)
            (*constructor)();
        main();
    }

    // libounce's needs data that the game's threads don't have
    _reent* __getreent() { return _impure_ptr; }

    void* _sbrk_r(_reent* reent, ptrdiff_t size)
    {
        alignas(16) static char heap[HeapSize];
        static size_t used;
        if (size > (ptrdiff_t)(HeapSize - used))
        {
            reent->_errno = ENOMEM;
            return (void*)-1;
        }
        used += size;
        return heap + used - size;
    }

    void __libc_lock_acquire(_LOCK_T*) {}
    void __libc_lock_release(_LOCK_T*) {}
    void __libc_lock_acquire_recursive(_LOCK_RECURSIVE_T*) {}
    void __libc_lock_release_recursive(_LOCK_RECURSIVE_T*) {}

    void __assert_func(const char* file, int line, const char* function, const char* expression) { Break(BreakReason_Assert, expression); }
}

// for std::string and the containers. the c++ library has these with exceptions, which need much more
template class std::basic_string<char>;

void* operator new(size_t size)
{
    if (void* data = malloc(size))
        return data;
    std::__throw_bad_alloc();
}
void operator delete(void* data) noexcept { free(data); }
void operator delete(void* data, size_t) noexcept { free(data); }

void std::__throw_bad_alloc() { Break(BreakReason_Panic, "out of memory"); }
void std::__throw_bad_array_new_length() { Break(BreakReason_Panic, "out of memory"); }
void std::__throw_length_error(const char* text) { Break(BreakReason_Panic, text); }
void std::__throw_logic_error(const char* text) { Break(BreakReason_Panic, text); }
void std::__throw_out_of_range_fmt(const char* text, ...) { Break(BreakReason_Panic, text); }

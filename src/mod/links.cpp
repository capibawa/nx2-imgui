#include "links.h"
#include "nx2-imgui/overlay.h"
#include <elf.h>
#include <string.h>

struct Module
{
    u64               Address, Size; // of its code
    const Elf64_Sym*  Symbols;
    const char*       Names;
    const u32         *Hash, *GnuHash; // newer sdks only have the second one
    const Elf64_Rela* Relocations[2];  // of variables and of functions
    size_t            Sizes[2];        // in bytes
};

static MemoryInfo Query(u64 address)
{
    MemoryInfo region = {};
    u32 page;
    svcQueryMemory(&region, &page, address);
    return region;
}

// not all code is a module's
static const Elf64_Dyn* FindDynamic(u64 module)
{
    const u64 header = module + ((const u32*)module)[1];
    if ((Query(header).perm & Perm_R) == 0 || memcmp((const void*)header, "MOD0", 4) != 0)
        return nullptr;
    return (const Elf64_Dyn*)(header + ((const s32*)header)[1]);
}

static Module ReadModule(const MemoryInfo& code, const Elf64_Dyn* dynamic)
{
    Module module = { .Address = code.addr, .Size = code.size };
    for (; dynamic->d_tag != DT_NULL; dynamic++)
    {
        const u64 address = code.addr + dynamic->d_un.d_ptr;
        switch (dynamic->d_tag)
        {
            case DT_SYMTAB:   module.Symbols = (const Elf64_Sym*)address; break;
            case DT_STRTAB:   module.Names = (const char*)address; break;
            case DT_HASH:     module.Hash = (const u32*)address; break;
            case DT_GNU_HASH: module.GnuHash = (const u32*)address; break;
            case DT_RELA:     module.Relocations[0] = (const Elf64_Rela*)address; break;
            case DT_RELASZ:   module.Sizes[0] = dynamic->d_un.d_val; break;
            case DT_JMPREL:   module.Relocations[1] = (const Elf64_Rela*)address; break;
            case DT_PLTRELSZ: module.Sizes[1] = dynamic->d_un.d_val; break;
        }
    }
    return module;
}

// in the order of their addresses, which is also the order the loader searches them in. starts with an empty one
static bool NextModule(Module* module)
{
    u64 address = module->Address + module->Size;
    while (true)
    {
        const MemoryInfo region = Query(address);
        if ((region.type == MemType_CodeStatic || region.type == MemType_CodeMutable) && (region.perm & Perm_Rx) == Perm_Rx)
            if (const Elf64_Dyn* dynamic = FindDynamic(region.addr))
            {
                *module = ReadModule(region, dynamic);
                return true;
            }
        address = region.addr + region.size;
        if (address <= region.addr)
            return false;
    }
}

// the symbols of a module that others can use
static const Elf64_Sym* FindSymbol(const Module& module, const char* name)
{
    if (module.GnuHash != nullptr)
    {
        u32 hash = 5381;
        for (const char* c = name; *c != 0; c++)
            hash = hash * 33 + (u8)*c;
        const u32 bucket_count = module.GnuHash[0], first = module.GnuHash[1], filter_size = module.GnuHash[2];
        const u32* buckets = module.GnuHash + 4 + 2 * filter_size;
        const u32* hashes = buckets + bucket_count - first;
        // the lowest bit of a hash is for the last one in the bucket
        for (u32 i = buckets[hash % bucket_count]; i >= first; i++)
        {
            if ((hashes[i] | 1) == (hash | 1) && strcmp(module.Names + module.Symbols[i].st_name, name) == 0)
                return &module.Symbols[i];
            if (hashes[i] & 1)
                break;
        }
    }
    else if (module.Hash != nullptr)
    {
        const u32 symbol_count = module.Hash[1];
        for (const Elf64_Sym* symbol = module.Symbols; symbol < module.Symbols + symbol_count; symbol++)
            if (symbol->st_shndx != SHN_UNDEF && strcmp(module.Names + symbol->st_name, name) == 0)
                return symbol;
    }
    return nullptr;
}

static void* FindFunction(const char* name)
{
    for (Module module = {}; NextModule(&module);)
        if (const Elf64_Sym* symbol = FindSymbol(module, name))
            return (void*)(module.Address + symbol->st_value);
    return nullptr;
}

static Link* FindLink(Link* links, int count, const char* name)
{
    for (Link* link = links; link < links + count; link++)
        if (strcmp(link->Name, name) == 0)
            return link;
    return nullptr;
}

Result Links_Replace(Link* links, int count, bool own_functions)
{
    for (Module module = {}; NextModule(&module);)
        for (int i = 0; i < 2; i++)
        {
            const Elf64_Rela* end = module.Relocations[i] + module.Sizes[i] / sizeof(Elf64_Rela);
            for (const Elf64_Rela* relocation = module.Relocations[i]; relocation < end; relocation++)
            {
                const u32 type = ELF64_R_TYPE(relocation->r_info);
                if (type != R_AARCH64_JUMP_SLOT && type != R_AARCH64_GLOB_DAT && type != R_AARCH64_ABS64)
                    continue;
                const Elf64_Sym& symbol = module.Symbols[ELF64_R_SYM(relocation->r_info)];
                Link* link = FindLink(links, count, module.Names + symbol.st_name);
                if (link == nullptr || (!own_functions && symbol.st_shndx != SHN_UNDEF))
                    continue;
                void** slot = (void**)(module.Address + relocation->r_offset);
                void* function = *slot;
                // games look up most functions at their first call. until then the link leads to code of the module that does that
                if ((u64)function - module.Address < module.Size)
                    function = FindFunction(link->Name);
                // the game can go on without some functions
                if (function == nullptr)
                    continue;
                if ((Query((u64)slot).perm & Perm_W) == 0)
                {
                    Overlay_Log("the game's links are read-only");
                    return MAKERESULT(Module_Libnx, LibnxError_BadInput);
                }
                link->Original = function;
                *slot = link->Replacement;
            }
        }
    return 0;
}

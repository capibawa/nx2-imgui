#include "game_names.h"
#include "../common/inflate.h"
#include "nx2-imgui/overlay.h"
#include <map>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// has the icon too. switch 2 games have larger ones than NsApplicationControlData has room for
static constexpr size_t ControlSize = 0x100000;

// newer games have more languages, and compress them
static bool UnpackTitles(NacpStruct& nacp)
{
    if (nacp.titles_data_format == 0)
        return true;
    static constexpr size_t capacity = 32 * sizeof(NacpLanguageEntry);
    const auto& packed = nacp.lang_data.compressed_data;
    u8* titles = (u8*)calloc(1, capacity);
    const bool ok = titles != nullptr && nacp.titles_data_format == 1 &&
        packed.buffer_size <= sizeof(packed.buffer) && Inflate(packed.buffer, packed.buffer_size, titles, capacity) != 0;
    if (ok)
    {
        memcpy(nacp.lang_data.lang, titles, sizeof(nacp.lang_data.lang));
        nacp.titles_data_format = 0;
    }
    free(titles);
    return ok;
}

// index 1 is the switch 2 edition of a game
static Result ReadTitle(u64 application_id, u8 index, std::string* out)
{
    auto* control = (NsApplicationControlData*)malloc(ControlSize);
    if (control == nullptr)
        return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    u64 size = 0;
    u32 unknown = 0;
    Result rc = nsGetApplicationControlData2(NsApplicationControlSource_Storage, application_id, control, ControlSize, 0, index, &size, &unknown);
    if (R_SUCCEEDED(rc) && (size < sizeof(NacpStruct) || !UnpackTitles(control->nacp)))
        rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
    NacpLanguageEntry* entry = nullptr;
    if (R_SUCCEEDED(rc))
        rc = nacpGetLanguageEntry(&control->nacp, &entry);
    if (entry != nullptr)
        out->assign(entry->name, strnlen(entry->name, sizeof(entry->name)));
    free(control);
    return rc;
}

std::string GetGameName(u64 id)
{
    static std::map<u64, std::string> names;
    const auto [known, is_new] = names.try_emplace(id);
    std::string& name = known->second;
    if (!name.empty())
        return name;
    const Result ns = nsInitialize();
    // a switch 2 edition runs with another id than the game it belongs to
    const u64 base_id = (id & 0x00FFFFFFFFFFFFFF) | 0x0100000000000000;
    const struct { u64 Id; u8 Index; } places[] = { { id, 0 }, { base_id, 1 }, { base_id, 0 } };
    for (const auto& place : places)
    {
        if (!name.empty())
            break;
        const Result rc = R_SUCCEEDED(ns) ? ReadTitle(place.Id, place.Index, &name) : ns;
        // it's tried again each time, but that would fill the log
        if (name.empty() && is_new)
            Overlay_Log("no name for %016lx in %016lx, %d: 0x%x", (unsigned long)id, (unsigned long)place.Id, place.Index, rc);
    }
    if (R_SUCCEEDED(ns))
        nsExit();
    if (!name.empty())
        return name;
    char text[17];
    snprintf(text, sizeof(text), "%016lx", (unsigned long)id);
    return text;
}

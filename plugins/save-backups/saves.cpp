#include "saves.h"
#include "nx2-imgui/overlay.h"
#include "owners.h"
#include <memory>
#include <stdio.h>
#include <string.h>

static constexpr FsSaveDataSpaceId Space = FsSaveDataSpaceId_User;

Result OpenSave::Open(const Save& save, bool is_read_only)
{
    Close();
    const Result rc = is_read_only ? fsOpenReadOnlySaveDataFileSystem(&Fs, Space, &save.Attribute) : fsOpenSaveDataFileSystem(&Fs, Space, &save.Attribute);
    m_IsOpen = R_SUCCEEDED(rc);
    return rc;
}

void OpenSave::Close()
{
    if (m_IsOpen)
        fsFsClose(&Fs);
    m_IsOpen = false;
}

static Owners ReadOwners() { return Owners(fsdevGetDeviceFileSystem("sdmc")); }

static Owner FindOwner(const Owners& owners, u64 title, const FsSaveDataAttribute& attribute)
{
    return attribute.save_data_type == FsSaveDataType_Account ? owners.Find(title, attribute.uid, attribute.save_data_index) : Owner();
}

static void SetOwner(const Owner& owner, Save* save)
{
    save->IsKnown = owner.IsKnown;
    save->Id = owner.Id != 0 ? owner.Id : save->Title;
    save->Key = GetUserKey(save->Key);
    if (!owner.Slot.empty())
        save->Key += "@" + owner.Slot;
    save->Name = owner.Name;
    save->Tool = owner.Tool;
}

static std::string GetKey(const FsSaveDataInfo& info)
{
    char text[48];
    if (info.save_data_type == FsSaveDataType_Device)
        snprintf(text, sizeof(text), "shared");
    else
        snprintf(text, sizeof(text), "%016lx%016lx", (unsigned long)info.uid.uid[0], (unsigned long)info.uid.uid[1]);
    return info.save_data_index == 0 ? text : std::string(text) + "-" + std::to_string(info.save_data_index);
}

Result Saves_List(std::vector<Save>* out)
{
    static constexpr s64 max_read = 16;
    out->clear();
    if (!Overlay_OpenSdCard())
        return FsNotFound; // it says whose saves they are
    const Owners owners = ReadOwners();
    FsSaveDataInfoReader reader;
    Result rc = fsOpenSaveDataInfoReader(&reader, Space);
    if (R_FAILED(rc))
        return rc;
    const auto infos = std::make_unique<FsSaveDataInfo[]>(max_read);
    s64 count = 0;
    do
    {
        rc = fsSaveDataInfoReaderRead(&reader, infos.get(), max_read, &count);
        for (s64 i = 0; R_SUCCEEDED(rc) && i < count; i++)
        {
            const FsSaveDataInfo& info = infos[i];
            if ((info.save_data_type != FsSaveDataType_Account && info.save_data_type != FsSaveDataType_Device) || info.save_data_rank != FsSaveDataRank_Primary)
                continue;
            Save save = { .Key = GetKey(info), .Title = info.application_id, .SaveId = info.save_data_id, .Attribute = {} };
            save.Attribute.application_id = info.application_id;
            save.Attribute.uid = info.uid;
            save.Attribute.save_data_type = info.save_data_type;
            save.Attribute.save_data_rank = info.save_data_rank;
            save.Attribute.save_data_index = info.save_data_index;
            SetOwner(FindOwner(owners, save.Title, save.Attribute), &save);
            out->push_back(save);
        }
    }
    while (R_SUCCEEDED(rc) && count > 0);
    fsSaveDataInfoReaderClose(&reader);
    // a tool can say another edition than the one that has the save of the installed game. they have one list of backups
    for (Save& save : *out)
        if (save.IsKnown && save.Id != save.Title)
            for (const Save& other : *out)
                if (IsSameGame(other.Title, save.Id))
                    save.Id = other.Title;
    return rc;
}

bool Saves_IsStillFrom(const Save& save)
{
    Save now = save;
    SetOwner(FindOwner(ReadOwners(), save.Title, save.Attribute), &now);
    return now.IsKnown && IsSameGame(now.Id, save.Id) && now.Key == save.Key;
}

Result Saves_GetSpace(const Save& save, SaveSpace* out)
{
    FsSaveDataExtraData data = {};
    const Result rc = fsReadSaveDataFileSystemExtraDataBySaveDataSpaceId(&data, sizeof(data), Space, save.SaveId);
    *out = { data.data_size, data.journal_size };
    return rc;
}

Result Saves_Extend(const Save& save, const SaveSpace& space) { return fsExtendSaveDataFileSystem(Space, save.SaveId, space.Data, space.Journal); }

std::string Saves_GetUserName(const Save& save)
{
    if (!accountUidIsValid(&save.Attribute.uid))
        return "";
    AccountProfileBase base = {};
    Result rc = accountInitialize(AccountServiceType_System);
    if (R_SUCCEEDED(rc))
    {
        AccountProfile profile;
        rc = accountGetProfile(&profile, save.Attribute.uid);
        if (R_SUCCEEDED(rc))
        {
            rc = accountProfileGet(&profile, nullptr, &base);
            accountProfileClose(&profile);
        }
        accountExit();
    }
    if (R_FAILED(rc))
        Overlay_Log("no name for user %s: 0x%x", save.Key.c_str(), rc);
    return std::string(base.nickname, strnlen(base.nickname, sizeof(base.nickname)));
}

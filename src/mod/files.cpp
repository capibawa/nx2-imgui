#include "files.h"
#include "nx2-imgui/mod.h"
#include "nx2-imgui/overlay.h"
#include "service.h"
#include <kaihen.h>
#include <algorithm>
#include <string.h>

static constexpr Result AlreadyExists = MAKERESULT(2, 2);

enum { Root_OpenSdCard = 18 };
enum { Folder_CreateFile = 0, Folder_DeleteFile = 1, Folder_CreateFolder = 2, Folder_RenameFile = 5, Folder_OpenFile = 8, Folder_Commit = 10 };
enum { File_Read = 0, File_Write = 1, File_GetSize = 4 };

static Service g_SdCard;

Path::Path(std::initializer_list<const char*> parts)
{
    size_t used = 0;
    for (const char* part : parts)
    {
        if (used == 0 && strncmp(part, "sdmc:", 5) == 0)
            part += 5;
        const size_t size = strlen(part);
        if (size >= sizeof(Text) - used)
        {
            Text[0] = 0;
            return;
        }
        memcpy(Text + used, part, size);
        used += size;
    }
}

bool Files_Check(Result rc, const char* action, const Path& path)
{
    if (R_FAILED(rc))
        Overlay_Log("can't %s %s: 0x%x", action, path.Text, rc);
    return R_SUCCEEDED(rc);
}

// ---- the commands of fs

static constexpr u32 PathBuffer = SfBufferAttr_HipcPointer | SfBufferAttr_In;

static Result SendPath(u32 command, const Path& path)
{
    return serviceDispatch(&g_SdCard, command, .buffer_attrs = { PathBuffer }, .buffers = { { path.Text, sizeof(path.Text) } });
}

static Result Create(const Path& path)
{
    const struct { u32 Options; u64 Size; } in = {};
    return serviceDispatchIn(&g_SdCard, Folder_CreateFile, in, .buffer_attrs = { PathBuffer }, .buffers = { { path.Text, sizeof(path.Text) } });
}

static Result Rename(const Path& from, const Path& to)
{
    return serviceDispatch(&g_SdCard, Folder_RenameFile, .buffer_attrs = { PathBuffer, PathBuffer },
        .buffers = { { from.Text, sizeof(from.Text) }, { to.Text, sizeof(to.Text) } });
}

static Result Open(Service* out, const Path& path, u32 mode)
{
    return serviceDispatchIn(&g_SdCard, Folder_OpenFile, mode, .buffer_attrs = { PathBuffer }, .buffers = { { path.Text, sizeof(path.Text) } },
        .out_num_objects = 1, .out_objects = out);
}

static Result Commit() { return serviceDispatch(&g_SdCard, Folder_Commit); }

struct Transfer { u32 Options, Reserved; u64 Offset, Size; };

static Result Write(Service* file, u64 offset, const void* data, size_t size)
{
    const Transfer in = { FsWriteOption_Flush, 0, offset, size };
    return serviceDispatchIn(file, File_Write, in, .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In | SfBufferAttr_HipcMapTransferAllowsNonSecure },
        .buffers = { { data, size } });
}

static Result Read(Service* file, void* out, size_t size)
{
    const Transfer in = { 0, 0, 0, size };
    u64 count = 0;
    const Result rc = serviceDispatchInOut(file, File_Read, in, count,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out | SfBufferAttr_HipcMapTransferAllowsNonSecure }, .buffers = { { out, size } });
    return R_SUCCEEDED(rc) && count != size ? MAKERESULT(Module_Libnx, LibnxError_IoError) : rc;
}

// ---- files

// a game may not open it, but kaihen gives its own access to homebrew and to modules in games
static Result OpenSdCard(Service* out)
{
    Service ro = {}, hen = {}, root = {};
    Result rc = Service_OpenRo(&ro);
    if (R_FAILED(rc))
        return rc;
    rc = kaihenOpenHomebrewSession(&ro, &hen);
    serviceClose(&ro);
    if (R_FAILED(rc))
        return rc;
    Handle handle = INVALID_HANDLE;
    rc = henGetFilesystemRoot(&hen, &handle);
    serviceClose(&hen);
    if (R_FAILED(rc))
        return rc;
    serviceCreate(&root, handle);
    rc = serviceDispatch(&root, Root_OpenSdCard, .out_num_objects = 1, .out_objects = out);
    serviceClose(&root);
    return rc;
}

bool Overlay_OpenSdCard()
{
    if (g_SdCard.session != INVALID_HANDLE)
        return true;
    const Result rc = OpenSdCard(&g_SdCard);
    if (R_FAILED(rc))
        Overlay_Log("can't open the sd card: 0x%x", rc);
    return R_SUCCEEDED(rc);
}

static Result CreateFolders(const Path& path)
{
    Path folder({});
    for (size_t i = 0; path.Text[i] != 0; i++)
    {
        if (i > 0 && path.Text[i] == '/')
            if (const Result rc = SendPath(Folder_CreateFolder, folder); R_FAILED(rc) && rc != AlreadyExists)
                return rc;
        folder.Text[i] = path.Text[i];
    }
    return 0;
}

static Result CreateWithFolders(const Path& path)
{
    Result rc = Create(path);
    if (rc == Mod_FileNotFound && R_SUCCEEDED(rc = CreateFolders(path)))
        rc = Create(path);
    return rc;
}

Result Files_Delete(const Path& path)
{
    const Result rc = SendPath(Folder_DeleteFile, path);
    return rc == Mod_FileNotFound ? 0 : rc;
}

Result Mod_ReadFile(const char* path, void* out, size_t size, u64* file_size)
{
    Service file = {};
    Result rc = Open(&file, Path({ path }), FsOpenMode_Read);
    if (R_FAILED(rc))
        return rc;
    rc = serviceDispatchOut(&file, File_GetSize, *file_size);
    if (R_SUCCEEDED(rc) && std::min<u64>(size, *file_size) != 0)
        rc = Read(&file, out, std::min<u64>(size, *file_size));
    serviceClose(&file);
    return rc;
}

static Result Append(const Path& path, const void* data, size_t size)
{
    static constexpr u32 mode = FsOpenMode_Write | FsOpenMode_Append;
    Service file = {};
    Result rc = Open(&file, path, mode);
    if (rc == Mod_FileNotFound)
    {
        rc = CreateWithFolders(path);
        if (R_SUCCEEDED(rc))
            rc = Open(&file, path, mode);
    }
    if (R_FAILED(rc))
        return rc;
    u64 end;
    rc = serviceDispatchOut(&file, File_GetSize, end);
    if (R_SUCCEEDED(rc) && size != 0)
        rc = Write(&file, end, data, size);
    serviceClose(&file);
    return R_SUCCEEDED(rc) ? Commit() : rc;
}

Result Mod_AppendFile(const char* path, const void* data, size_t size) { return Append(Path({ path }), data, size); }

bool Overlay_ReplaceFile(const char* text_path, const char* text_temporary, const void* data, size_t size)
{
    const Path path({ text_path }), temporary({ text_temporary });
    // if the last time was cut off, this can be the only copy. renaming can't replace a file on the sd card
    Rename(temporary, path);
    Result rc = Files_Delete(temporary);
    if (R_SUCCEEDED(rc))
        rc = Append(temporary, data, size);
    if (R_FAILED(rc))
        Files_Delete(temporary);
    if (R_SUCCEEDED(rc))
        rc = Files_Delete(path);
    if (R_SUCCEEDED(rc))
        rc = Rename(temporary, path);
    // the folder can be missing, if the temporary file is in another one
    if (rc == Mod_FileNotFound && R_SUCCEEDED(rc = CreateFolders(path)))
        rc = Rename(temporary, path);
    if (R_SUCCEEDED(rc))
        rc = Commit();
    return Files_Check(rc, "write", path);
}

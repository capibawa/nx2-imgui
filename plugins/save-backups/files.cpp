#include "files.h"
#include <algorithm>
#include <memory>
#include <string.h>

static constexpr u64 BlockSize = 0x4000; // of a save
static constexpr u64 PartSize = 0x40000; // that is copied at once
static constexpr u64 MaxTextSize = 0x4000;
static constexpr Result FsPathTooLong = MAKERESULT(2, 6003);
static constexpr Result FsShorter = MAKERESULT(2, 3005); // than its folder says

namespace
{
// fs always reads all of it, so the rest has to be there
struct RealPath
{
    char Text[FS_MAX_PATH] = {};

    Result Set(const std::string& path)
    {
        if (path.size() >= sizeof(Text))
            return FsPathTooLong;
        strcpy(Text, path.empty() ? "/" : path.c_str());
        return 0;
    }
};

class File
{
public:
    File() = default;
    File(const File&) = delete;
    ~File() { Close(); }

    Result Open(FsFileSystem* fs, const std::string& path, u32 mode)
    {
        RealPath real;
        Result rc = real.Set(path);
        if (R_SUCCEEDED(rc))
            rc = fsFsOpenFile(fs, real.Text, mode, &Fs);
        m_IsOpen = R_SUCCEEDED(rc);
        return rc;
    }

    void Close()
    {
        if (m_IsOpen)
            fsFileClose(&Fs);
        m_IsOpen = false;
    }

    bool   IsOpen() const { return m_IsOpen; }
    FsFile Fs; // only while it's open

private:
    bool m_IsOpen = false;
};

// writes files, and commits before there are too many changes
class Writer
{
public:
    // 0 for never
    Writer(const Folder& to, u64 commit_size) : m_To(to), m_CommitSize(commit_size) {}

    bool HasCommitted() const { return m_HasCommitted; }
    u64  GetPartSize() const { return m_CommitSize == 0 ? PartSize : std::min(PartSize, m_CommitSize); }

    Result AddFolder(const std::string& path)
    {
        RealPath real;
        Result rc = real.Set(m_To.Path + path);
        if (R_SUCCEEDED(rc))
            rc = Reserve(BlockSize);
        return R_SUCCEEDED(rc) ? fsFsCreateDirectory(m_To.Fs, real.Text) : rc;
    }

    Result StartFile(const std::string& path, u64 size)
    {
        RealPath real;
        Result rc = real.Set(m_To.Path + path);
        if (R_SUCCEEDED(rc))
            rc = Reserve(BlockSize);
        if (R_SUCCEEDED(rc))
            rc = fsFsCreateFile(m_To.Fs, real.Text, size, 0);
        m_Path = m_To.Path + path;
        return R_SUCCEEDED(rc) ? m_File.Open(m_To.Fs, m_Path, FsOpenMode_Write) : rc;
    }

    Result Write(u64 offset, const void* data, u64 size)
    {
        const Result rc = Reserve((size + BlockSize - 1) / BlockSize * BlockSize);
        return R_SUCCEEDED(rc) ? fsFileWrite(&m_File.Fs, offset, data, size, FsWriteOption_None) : rc;
    }

    Result EndFile()
    {
        const Result rc = fsFileFlush(&m_File.Fs);
        m_File.Close();
        return rc;
    }

    Result Commit()
    {
        // it can't be done while a file is open for writing
        const bool was_open = m_File.IsOpen();
        Result rc = was_open ? EndFile() : 0;
        if (R_SUCCEEDED(rc))
            rc = fsFsCommit(m_To.Fs);
        if (R_FAILED(rc))
            return rc;
        m_HasCommitted = true;
        m_Changed = 0;
        return was_open ? m_File.Open(m_To.Fs, m_Path, FsOpenMode_Write) : 0;
    }

private:
    Result Reserve(u64 size)
    {
        const Result rc = m_CommitSize != 0 && m_Changed + size > m_CommitSize && m_Changed != 0 ? Commit() : 0;
        m_Changed += size;
        return rc;
    }

    Folder      m_To;
    u64         m_CommitSize, m_Changed = 0;
    bool        m_HasCommitted = false;
    File        m_File;
    std::string m_Path;
};

// fnv-1a
struct Hash
{
    u64 Value = 0xcbf29ce484222325;

    void Add(const void* data, size_t size)
    {
        for (const u8* byte = (const u8*)data, *end = byte + size; byte != end; byte++)
            Value = (Value ^ *byte) * 0x100000001b3;
    }
};

class Reader
{
public:
    // without a writer, it only reads
    Reader(const Folder& from, const CanGoOn& can_go_on, Writer* writer, Contents* out)
        : m_From(from), m_CanGoOn(can_go_on), m_Writer(writer), m_Out(out), m_PartSize(writer != nullptr ? writer->GetPartSize() : PartSize),
          m_Part(std::make_unique<u8[]>(m_PartSize))
    {
        *out = {};
    }

    Result ReadFolder(const std::string& path)
    {
        std::vector<FileEntry> entries;
        Result rc = Files_List(m_From.Fs, m_From.Path + path, &entries);
        for (size_t i = 0; R_SUCCEEDED(rc) && i < entries.size(); i++)
        {
            const std::string child = path + "/" + entries[i].Name;
            if (!entries[i].IsFolder)
            {
                rc = ReadFile(child, entries[i].Size);
                continue;
            }
            Hash hash;
            hash.Add((child + "/").c_str(), child.size() + 1);
            m_Out->Hash += hash.Value;
            rc = m_Writer != nullptr ? m_Writer->AddFolder(child) : 0;
            if (R_SUCCEEDED(rc))
                rc = ReadFolder(child);
        }
        return rc;
    }

private:
    Result ReadFile(const std::string& path, u64 size)
    {
        if (!CanGoOnNow())
            return FilesStopped;
        File file;
        Result rc = file.Open(m_From.Fs, m_From.Path + path, FsOpenMode_Read);
        if (R_SUCCEEDED(rc) && m_Writer != nullptr)
            rc = m_Writer->StartFile(path, size);
        Hash hash;
        hash.Add(path.c_str(), path.size() + 1);
        for (u64 offset = 0; R_SUCCEEDED(rc) && offset < size;)
        {
            if (!CanGoOnNow())
                return FilesStopped;
            u64 read = 0;
            rc = fsFileRead(&file.Fs, offset, m_Part.get(), std::min(m_PartSize, size - offset), FsReadOption_None, &read);
            if (R_SUCCEEDED(rc) && read == 0)
                rc = FsShorter;
            if (R_SUCCEEDED(rc) && m_Writer != nullptr)
                rc = m_Writer->Write(offset, m_Part.get(), read);
            hash.Add(m_Part.get(), read);
            offset += read;
        }
        if (R_SUCCEEDED(rc) && m_Writer != nullptr)
            rc = m_Writer->EndFile();
        m_Out->Hash += hash.Value;
        m_Out->Size += size;
        m_Out->Files++;
        return rc;
    }

    // half of a save would be worse than one that is in use for a bit longer
    bool CanGoOnNow() const { return (m_Writer != nullptr && m_Writer->HasCommitted()) || m_CanGoOn(); }

    Folder                m_From;
    const CanGoOn&        m_CanGoOn;
    Writer*               m_Writer;
    Contents*             m_Out;
    u64                   m_PartSize;
    std::unique_ptr<u8[]> m_Part;
};
}

bool Files_IsCardFull(Result rc) { return (rc & 0x1FF) == 2 && rc >> 9 >= 30 && rc >> 9 <= 45; }

Result Files_List(FsFileSystem* fs, const std::string& folder, std::vector<FileEntry>* out)
{
    static constexpr s64 max_read = 16;
    out->clear();
    RealPath real;
    Result rc = real.Set(folder);
    FsDir dir;
    if (R_SUCCEEDED(rc))
        rc = fsFsOpenDirectory(fs, real.Text, FsDirOpenMode_ReadDirs | FsDirOpenMode_ReadFiles, &dir);
    if (R_FAILED(rc))
        return rc;
    const auto entries = std::make_unique<FsDirectoryEntry[]>(max_read);
    s64 count = 0;
    do
    {
        rc = fsDirRead(&dir, &count, max_read, entries.get());
        for (s64 i = 0; R_SUCCEEDED(rc) && i < count; i++)
            out->push_back({ entries[i].name, entries[i].type == FsDirEntryType_Dir, (u64)entries[i].file_size });
    }
    while (R_SUCCEEDED(rc) && count > 0);
    fsDirClose(&dir);
    return rc;
}

Result Files_MakeFolder(FsFileSystem* fs, const std::string& path)
{
    RealPath real;
    for (size_t slash = path.find('/', 1);; slash = path.find('/', slash + 1))
    {
        Result rc = real.Set(path.substr(0, slash));
        if (R_SUCCEEDED(rc))
            rc = fsFsCreateDirectory(fs, real.Text);
        if ((R_FAILED(rc) && rc != FsExists) || slash == std::string::npos)
            return rc == FsExists ? 0 : rc;
    }
}

Result Files_RenameFolder(FsFileSystem* fs, const std::string& from, const std::string& to)
{
    RealPath real_from, real_to;
    Result rc = real_from.Set(from);
    if (R_SUCCEEDED(rc))
        rc = real_to.Set(to);
    return R_SUCCEEDED(rc) ? fsFsRenameDirectory(fs, real_from.Text, real_to.Text) : rc;
}

Result Files_RemoveFolder(FsFileSystem* fs, const std::string& path)
{
    RealPath real;
    const Result rc = real.Set(path);
    return R_SUCCEEDED(rc) ? fsFsDeleteDirectoryRecursively(fs, real.Text) : rc;
}

Result Files_RemoveFile(FsFileSystem* fs, const std::string& path)
{
    RealPath real;
    const Result rc = real.Set(path);
    return R_SUCCEEDED(rc) ? fsFsDeleteFile(fs, real.Text) : rc;
}

Result Files_ReadText(FsFileSystem* fs, const std::string& path, std::string* out)
{
    out->clear();
    File file;
    Result rc = file.Open(fs, path, FsOpenMode_Read);
    if (R_FAILED(rc))
        return rc;
    out->resize(MaxTextSize);
    u64 read = 0;
    rc = fsFileRead(&file.Fs, 0, out->data(), out->size(), FsReadOption_None, &read);
    out->resize(R_SUCCEEDED(rc) ? read : 0);
    return rc;
}

Result Files_ReadContents(const Folder& from, const CanGoOn& can_go_on, Contents* out)
{
    return Reader(from, can_go_on, nullptr, out).ReadFolder("");
}

Result Files_Copy(const Folder& from, const Folder& to, const CanGoOn& can_go_on, Contents* out)
{
    Writer writer(to, 0);
    return Reader(from, can_go_on, &writer, out).ReadFolder("");
}

Result Files_Restore(const Folder& from, FsFileSystem* save, u64 journal_size, const CanGoOn& can_go_on, Contents* out, bool* out_has_committed)
{
    // the names and sizes of files need some of it too, and it isn't known how much
    Writer writer({ save, "" }, std::max(journal_size / 2 / BlockSize, (u64)1) * BlockSize);
    RealPath root;
    (void)root.Set("");
    Result rc = fsFsCleanDirectoryRecursively(save, root.Text);
    if (R_SUCCEEDED(rc))
        rc = Reader(from, can_go_on, &writer, out).ReadFolder("");
    if (R_SUCCEEDED(rc))
        rc = can_go_on() || writer.HasCommitted() ? writer.Commit() : FilesStopped;
    *out_has_committed = writer.HasCommitted();
    return rc;
}

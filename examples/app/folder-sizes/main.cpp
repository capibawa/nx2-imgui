// adds up the sizes of the folders on the SD card in a thread, while the window keeps drawing

#include "../common/app.h"
#include "../common/widgets.h"
#include <algorithm>
#include <atomic>
#include <errno.h>
#include <mutex>
#include <stdio.h>
#include <string>
#include <string.h>
#include <strings.h>
#include <sys/statvfs.h>
#include <thread>
#include <vector>

struct Folder
{
    std::string Name;
    u64         Files = 0, Size = 0, Unreadable = 0;
};

static std::string GetCountText(u64 files) { return std::to_string(files) + (files == 1 ? " file" : " files"); }

struct Scan
{
    std::thread         Thread;
    std::atomic<bool>   IsRunning{false}, IsCancelled{false};
    std::atomic<u64>    Used{0}; // bytes on the whole card

    std::mutex          Mutex; // the thread changes the rest while the window shows it
    std::vector<Folder> Folders;
    Result              Error = 0; // from the last folder that can't be read
    std::string         Status = "See what takes up space on the SD card";
    bool                HasFailed = false; // Status says why

    void Start()
    {
        Stop(); // an earlier thread is over, but not joined
        Folders.clear();
        Used = 0;
        Error = 0;
        HasFailed = false;
        IsCancelled = false;
        IsRunning = true;
        Thread = std::thread([this]
        {
            Run();
            IsRunning = false;
        });
    }

    // the thread only finishes what it's reading, up to 64 files
    void Stop()
    {
        IsCancelled = true;
        if (Thread.joinable())
            Thread.join();
    }

    Folder GetTotal() const
    {
        Folder total;
        for (const Folder& folder : Folders)
        {
            total.Files += folder.Files;
            total.Size += folder.Size;
            total.Unreadable += folder.Unreadable;
        }
        return total;
    }

    void Run()
    {
        struct statvfs card;
        if (statvfs("sdmc:/", &card) != 0)
        {
            const std::lock_guard lock(Mutex);
            Status = std::string("Can't read the SD card: ") + strerror(errno);
            HasFailed = true;
            return;
        }
        Used = (card.f_blocks - card.f_bfree) * card.f_frsize;

        AddRow("Files not in a folder");
        std::vector<std::string> names = ReadFolder("sdmc:/");
        std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
        for (const std::string& name : names)
        {
            if (IsCancelled)
                break;
            AddRow(name);
            // a list of what is left. a function that calls itself could need more than the 128 KB stack of a thread
            std::vector<std::string> paths = { "sdmc:/" + name };
            while (!paths.empty() && !IsCancelled)
            {
                const std::string path = std::move(paths.back());
                paths.pop_back();
                for (const std::string& folder : ReadFolder(path))
                    paths.push_back(path + "/" + folder);
            }
        }

        // not earlier, or the rows would move all the time
        const std::lock_guard lock(Mutex);
        std::stable_sort(Folders.begin(), Folders.end(), [](const Folder& a, const Folder& b) { return a.Size > b.Size; });
        const Folder total = GetTotal();
        Status = (IsCancelled ? "Cancelled after " : "") + GetCountText(total.Files) + ", " + Theme::GetSizeText(total.Size);
        if (total.Unreadable != 0)
        {
            char text[80];
            snprintf(text, sizeof(text), ". %lu folders can't be read: 0x%x", total.Unreadable, Error);
            Status += text;
        }
    }

    void AddRow(const std::string& name)
    {
        const std::lock_guard lock(Mutex);
        Folders.push_back({ name });
    }

    // adds the files in a folder to the last row, and returns the names of the folders in it
    std::vector<std::string> ReadFolder(const std::string& path)
    {
        std::vector<std::string> folders;
        const Result rc = ReadEntries(path, &folders);
        if (R_FAILED(rc))
        {
            const std::lock_guard lock(Mutex);
            Folders.back().Unreadable++;
            Error = rc;
        }
        return folders;
    }

    // not with readdir, which leaves out the sizes. stat would have to open each file
    Result ReadEntries(const std::string& path, std::vector<std::string>* folders)
    {
        FsFileSystem* card;
        char card_path[FS_MAX_PATH];
        if (fsdevTranslatePath(path.c_str(), &card, card_path) != 0) // too long
            return MAKERESULT(Module_Libnx, LibnxError_BadInput);
        FsDir folder;
        Result rc = fsFsOpenDirectory(card, card_path, FsDirOpenMode_ReadDirs | FsDirOpenMode_ReadFiles, &folder);
        if (R_FAILED(rc))
            return rc;
        std::vector<FsDirectoryEntry> entries(64);
        s64 count = 0;
        do
        {
            rc = fsDirRead(&folder, &count, entries.size(), entries.data());
            const std::lock_guard lock(Mutex);
            for (s64 i = 0; R_SUCCEEDED(rc) && i < count; i++)
            {
                if (entries[i].type == FsDirEntryType_Dir)
                    folders->push_back(entries[i].name);
                else
                {
                    Folders.back().Files++;
                    Folders.back().Size += entries[i].file_size;
                }
            }
        }
        while (R_SUCCEEDED(rc) && count > 0 && !IsCancelled);
        fsDirClose(&folder);
        return rc;
    }
};

static void DrawNumber(const std::string& text)
{
    ImGui::TableNextColumn();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(text.c_str()).x);
    ImGui::TextUnformatted(text.c_str());
}

static void DrawFolders(const std::vector<Folder>& folders)
{
    ImGui::BeginChild("Folders", ImVec2(), ImGuiChildFlags_FrameStyle);
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(0, 10));
    ImGui::PushStyleColor(ImGuiCol_TableBorderLight, Theme::LineColor);
    if (ImGui::BeginTable("Folders", 3, ImGuiTableFlags_BordersInnerH))
    {
        ImGui::TableSetupColumn("Folder", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Files", ImGuiTableColumnFlags_WidthFixed, 120);
        ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 140);
        for (const Folder& folder : folders)
        {
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", folder.Name.c_str());
            if (folder.Unreadable != 0)
                ImGui::TextDisabled("%lu unreadable", folder.Unreadable);
            DrawNumber(GetCountText(folder.Files));
            DrawNumber(Theme::GetSizeText(folder.Size));
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    Theme::DragWindow();
    ImGui::EndChild();
}

// next to the button, and below it
static void DrawScan(const Scan& scan)
{
    ImGui::SameLine();
    if (scan.IsRunning)
    {
        const Folder total = scan.GetTotal();
        const u64 used = scan.Used;
        DrawProgress(used == 0 ? 0 : (float)total.Size / used, ImGui::CalcTextSize("100000 files").x, GetCountText(total.Files));
    }
    else
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(scan.Status.c_str());
    }
    DrawFolders(scan.Folders);
}

static void DrawWindow(Scan& scan)
{
    BeginLargeWindow("Folder Sizes");
    // it stays the same button for imgui, or the controller's highlight would be gone
    static constexpr ImVec2 button_size(120, 0);
    const bool is_running = scan.IsRunning;
    if (is_running && Theme::Button("Cancel###Start", button_size))
        scan.IsCancelled = true;
    if (!is_running && Theme::MainButton("Start###Start", button_size))
        scan.Start();

    const std::lock_guard lock(scan.Mutex);
    if (scan.Folders.empty() && !scan.IsRunning)
        DrawPlaceholder(scan.Status.c_str(), scan.HasFailed ? Theme::ErrorColor : Theme::DimColor);
    else
        DrawScan(scan);
    Theme::EndWindow();
}

int main(int, char**)
{
    App app;
    app.Create();

    Scan scan;
    while (app.BeginFrame())
    {
        DrawWindow(scan);
        app.EndFrame();
    }

    scan.Stop();
    app.Destroy();
    return 0;
}

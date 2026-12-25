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

struct Scan
{
    std::thread         Thread;
    std::atomic<bool>   IsRunning{false}, IsCancelled{false};
    std::atomic<u64>    Used{0}; // bytes on the whole card

    std::mutex          Mutex; // the thread changes the rest while the window shows it
    std::vector<Folder> Folders;
    Result              Error = 0; // from the last folder that can't be read
    char                Status[80] = "See what takes up space on the SD card";

    void Start()
    {
        Stop(); // an earlier thread is over, but not joined
        Folders.clear();
        Used = 0;
        Error = 0;
        strcpy(Status, "Counting");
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
        Folder total = { "Total" };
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
            snprintf(Status, sizeof(Status), "Can't read the SD card: %s", strerror(errno));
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
        if (IsCancelled)
        {
            strcpy(Status, "Cancelled, the sizes aren't complete");
            return;
        }
        Used = GetTotal().Size; // files take a bit more space than their size, so the progress would end before 100%
        if (R_SUCCEEDED(Error))
            strcpy(Status, "Done");
        else
            snprintf(Status, sizeof(Status), "Done, but some folders can't be read: 0x%x", Error);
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

static void DrawRow(const std::string& name, const std::string& files, const std::string& size)
{
    ImGui::TableNextColumn();
    ImGui::TextWrapped("%s", name.c_str());
    for (const std::string& number : { files, size })
    {
        ImGui::TableNextColumn();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(number.c_str()).x);
        ImGui::TextUnformatted(number.c_str());
    }
}

static void DrawFolder(const Folder& folder)
{
    const std::string unreadable = folder.Unreadable == 0 ? "" : " (" + std::to_string(folder.Unreadable) + " unreadable)";
    DrawRow(folder.Name + unreadable, std::to_string(folder.Files), GetSizeText(folder.Size));
}

static void DrawWindow(Scan& scan)
{
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), 0, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(800, 640));
    ImGui::Begin("Folder sizes", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);

    // it stays the same button for imgui, or the controller's highlight would be gone
    const bool is_running = scan.IsRunning;
    if (ImGui::Button(is_running ? "Cancel###Start" : "Start###Start", ImVec2(100, 0)))
    {
        if (is_running)
            scan.IsCancelled = true;
        else
            scan.Start();
    }

    const std::lock_guard lock(scan.Mutex);
    const Folder total = scan.GetTotal();
    const u64 used = scan.Used;
    ImGui::SameLine();
    ImGui::ProgressBar(used == 0 ? 0 : (float)total.Size / used, ImVec2(-FLT_MIN, 0));
    ImGui::TextUnformatted(scan.Status);
    ImGui::Spacing();

    if (ImGui::BeginTable("Folders", 3, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter))
    {
        ImGui::TableSetupColumn("Folder", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Files", ImGuiTableColumnFlags_WidthFixed, 100);
        ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 120);
        ImGui::TableSetupScrollFreeze(0, 2);
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
        DrawRow("Folder", "Files", "Size");
        DrawFolder(total);
        for (const Folder& folder : scan.Folders)
            DrawFolder(folder);
        ScrollWithFinger();
        ImGui::EndTable();
    }
    ImGui::End();
}

int main(int, char**)
{
    App app;
    app.Create();
    App::Check(ImGui_ImplOunce_AddSharedFonts(20)); // folder names can have letters that imgui's font doesn't have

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

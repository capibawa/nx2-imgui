// downloads a picture or a text in a thread, and shows it

#include "../common/picture.h"
#include "../common/widgets.h"
#include "http.h"
#include <memory>
#include <thread>

// stb_image isn't made for pictures from strangers, and names wuffs for that. without the other formats there is less to attack
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_MAX_DIMENSIONS 4096 // up to 64 MB of pixels, a few times while it's decoded and copied to the gpu
#define STBI_FAILURE_USERMSG
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

struct Job
{
    HttpDownload      Http;
    bool              IsReceived = false;
    stbi_uc*          Pixels = nullptr;
    int               Width = 0, Height = 0;
    std::string       Error;
    std::atomic<bool> IsDone{false}; // the thread doesn't use any of it after this
    std::thread       Thread;

    explicit Job(const char* url)
    {
        Http.Url = url;
        Thread = std::thread([this]
        {
            Run();
            IsDone = true;
        });
    }

    ~Job()
    {
        Http_Cancel(&Http);
        Thread.join();
        stbi_image_free(Pixels);
    }

    void Run()
    {
        IsReceived = Http_Get(&Http);
        if (!IsReceived)
        {
            Error = Http.IsCancelled ? "Cancelled" : Http.Error;
            return;
        }
        const std::string& body = Http.Body;
        Pixels = stbi_load_from_memory((const stbi_uc*)body.data(), body.size(), &Width, &Height, nullptr, 4);
        // nearly every file has a zero in it, but no text
        if (Pixels == nullptr && body.find('\0') != std::string::npos)
            Error = std::string("Can't show this file: ") + stbi_failure_reason();
    }
};

struct Viewer
{
    char                 Url[500] = "https://www.gstatic.com/webp/gallery/1.jpg"; // the keyboard doesn't take more
    std::unique_ptr<Job> Current;
    Picture              Image;
    bool                 HasImage = false;
    TextView             Text; // of the job

    void Start(App& app)
    {
        if (HasImage)
            Image.Destroy(app);
        HasImage = false;
        Text.Reset();
        Current = std::make_unique<Job>(Url);
    }
};

static void DrawProgress(const HttpDownload& http)
{
    const size_t received = http.Received, size = http.Size;
    const std::string text = received == 0 ? "Connecting" : GetSizeText(received) + (size == 0 ? "" : " of " + GetSizeText(size));
    // a negative one goes round and round
    ImGui::ProgressBar(size == 0 ? -(float)ImGui::GetTime() : (float)received / size, ImVec2(-220, 0), "");
    ImGui::SameLine();
    ImGui::TextUnformatted(text.c_str());
}

static void DrawPicture(const Picture& picture)
{
    const ImVec2 space = ImGui::GetContentRegionAvail();
    const float scale = std::min({ 1.0f, space.x / picture.Width, space.y / picture.Height });
    ImGui::Image(picture.Id, ImVec2(picture.Width * scale, picture.Height * scale));
}

static void DrawResult(App& app, Viewer& viewer)
{
    Job& job = *viewer.Current;
    if (job.IsReceived)
    {
        const std::string pixels = job.Width == 0 ? "" : ", " + std::to_string(job.Width) + " x " + std::to_string(job.Height);
        const char* type = job.Http.Type.empty() ? "Unknown type" : job.Http.Type.c_str();
        ImGui::Text("%.80s, %s%s", type, GetSizeText(job.Http.Body.size()).c_str(), pixels.c_str());
    }
    if (job.Pixels != nullptr)
    {
        viewer.Image.Create(app, job.Pixels, job.Width, job.Height);
        viewer.HasImage = true;
        stbi_image_free(job.Pixels);
        job.Pixels = nullptr;
    }
    if (viewer.HasImage)
        DrawPicture(viewer.Image);
    else if (!job.Error.empty())
        ImGui::TextWrapped("%s", job.Error.c_str());
    else
        viewer.Text.Draw(job.Http.Body);
}

static void DrawWindow(App& app, Viewer& viewer)
{
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), 0, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(1200, 680));
    ImGui::Begin("Download", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);

    static constexpr float ButtonWidth = 120;
    const auto is_running = [&] { return viewer.Current != nullptr && !viewer.Current->IsDone; };
    const bool was_running = is_running();
    ImGui::BeginDisabled(was_running);
    ImGui::SetNextItemWidth(-ButtonWidth - ImGui::GetStyle().ItemSpacing.x);
    bool is_start = ImGui::InputText("##Address", viewer.Url, sizeof(viewer.Url), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::EndDisabled();
    // the field is about to be disabled, so the controller goes on to the button
    if (is_start)
        ImGui::SetKeyboardFocusHere();
    ImGui::SameLine();
    // it stays the same button for imgui, or the controller's highlight would be gone
    if (ImGui::Button(was_running ? "Cancel###Download" : "Download###Download", ImVec2(ButtonWidth, 0)))
    {
        if (was_running)
            Http_Cancel(&viewer.Current->Http);
        else
            is_start = true;
    }
    ImGui::SetItemDefaultFocus();
    if (is_start)
        viewer.Start(app);

    ImGui::AlignTextToFramePadding();
    if (viewer.Current == nullptr)
        ImGui::TextDisabled("PNG, JPEG or text, up to %zu MB", HttpDownload::MaxSize >> 20);
    else if (is_running())
        DrawProgress(viewer.Current->Http);
    else
        DrawResult(app, viewer);
    ImGui::End();
}

int main(int, char**)
{
    App app;
    app.Create();
    App::Check(ImGui_ImplOunce_AddSharedFonts(20)); // a text can have letters that imgui's font doesn't have
    App::Check(socketInitializeDefault());
    App::Check(sslInitialize(1)); // for one thread

    Viewer viewer;
    while (app.BeginFrame())
    {
        DrawWindow(app, viewer);
        app.EndFrame();
    }

    viewer.Current = nullptr; // waits for its thread
    sslExit();
    socketExit();
    app.Destroy(); // the picture is freed after this, when the gpu doesn't use it anymore
    return 0;
}

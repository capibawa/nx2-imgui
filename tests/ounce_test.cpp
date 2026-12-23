// runs the platform backend on a pc with a fake libounce. the keyboard acts like the real one

#define IMGUI_DEFINE_MATH_OPERATORS
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_ounce.h"
#include <functional>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

using Ui = std::function<void()>;
using Edit = std::function<std::u16string(std::u16string)>;

static int g_Failures;
static Edit g_Edit; // what the user does in the keyboard
static int g_Shown; // how often the keyboard opened
static u32 g_MaxLength;
static Result g_CreateResult, g_ShowResult;

static void Check(bool ok, const char* name)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", name);
    g_Failures += !ok;
}

ssize_t utf8_to_utf16(u16* out, const u8* in, size_t len)
{
    size_t units = 0;
    const auto put = [&](u32 unit) { if (out != nullptr && units < len) out[units] = (u16)unit; units++; };
    while (*in != 0)
    {
        const int extra = *in < 0x80 ? 0 : *in < 0xC0 ? -1 : *in < 0xE0 ? 1 : *in < 0xF0 ? 2 : 3;
        if (extra < 0)
            return -1;
        u32 c = extra == 0 ? *in : *in & (0x3F >> extra);
        in++;
        for (int i = 0; i < extra; i++, in++)
        {
            if ((*in & 0xC0) != 0x80)
                return -1;
            c = c << 6 | (*in & 0x3F);
        }
        if (c >= 0x10000)
        {
            put(0xD800 + ((c - 0x10000) >> 10));
            put(0xDC00 + ((c - 0x10000) & 0x3FF));
        }
        else
            put(c);
    }
    return (ssize_t)units;
}

Result swkbdCreate(SwkbdConfig* config, s32)
{
    *config = {};
    if (g_CreateResult == 0)
        config->workbuf = (u8*)calloc(1, 0x1000);
    return g_CreateResult;
}

void swkbdClose(SwkbdConfig* config)
{
    free(config->workbuf);
    *config = {};
}

// cuts text to 500 units and turns tabs into spaces, like the real one
Result swkbdShow(SwkbdConfig* config, char* out, size_t out_size)
{
    const auto& arg = config->arg.arg.arg;
    const size_t limit = arg.stringLenMax != 0 ? arg.stringLenMax : 500;
    std::u16string text((const char16_t*)(config->workbuf + arg.initialStringOffset), arg.initialStringSize);
    for (char16_t& c : text)
        if (c == '\t')
            c = ' ';
    g_Shown++;
    g_MaxLength = arg.stringLenMax;
    text = g_Edit(text.substr(0, limit)).substr(0, limit);
    if (g_ShowResult != 0)
        return g_ShowResult;

    std::string utf8;
    for (char16_t c : text)
    {
        char buf[5];
        utf8.append(buf, ImTextCharToUtf8(buf, c));
    }
    IM_ASSERT(utf8.size() < out_size);
    memcpy(out, utf8.c_str(), utf8.size() + 1);
    return 0;
}

static Result Frame(const Ui& ui)
{
    g_Tick += 16'666'667;
    const Result rc = ImGui_ImplOunce_NewFrame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(700, 600));
    ImGui::Begin("Test", nullptr, ImGuiWindowFlags_NoTitleBar);
    ui();
    ImGui::End();
    ImGui::Render();
    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
    {
        const bool destroy = tex->Status == ImTextureStatus_WantDestroy;
        if (tex->Status == ImTextureStatus_OK || tex->Status == ImTextureStatus_Destroyed)
            continue;
        tex->SetTexID(destroy ? ImTextureID_Invalid : (ImTextureID)1);
        tex->SetStatus(destroy ? ImTextureStatus_Destroyed : ImTextureStatus_OK);
    }
    return rc;
}

// returns the first error
static Result Frames(int count, const Ui& ui)
{
    Result first = 0;
    for (int i = 0; i < count; i++)
    {
        const Result rc = Frame(ui);
        if (first == 0)
            first = rc;
    }
    return first;
}

static void Touch(float x, float y) { g_Touch = { 1, { { (u32)x, (u32)y } } }; }
static ImVec2 LastItemCenter() { return (ImGui::GetItemRectMin() + ImGui::GetItemRectMax()) * 0.5f; }

static Result Tap(ImVec2 pos, const Ui& ui)
{
    Touch(pos.x, pos.y);
    Result rc = Frames(4, ui);
    g_Touch = {};
    const Result after = Frames(200, ui);
    return rc != 0 ? rc : after;
}

static void Reset(const Edit& edit)
{
    g_Touch = {};
    g_Pointer = {};
    g_Buttons = 0;
    g_CreateResult = g_ShowResult = 0;
    ImGui::ClearActiveID();
    Frames(200, [] {}); // until the mouse is idle
    g_Edit = edit;
    g_Shown = 0;
    g_MaxLength = ~0u;
}

static std::u16string Append(std::u16string s) { return s + u"!"; }
static std::u16string CutLast(std::u16string s) { s.pop_back(); return s; }

// taps a field and compares the text afterwards. max is the expected length limit, or -1 if the keyboard must stay closed
static void TestText(const char* name, const std::string& text, int capacity, ImGuiInputTextFlags flags, const Edit& edit, const std::string& expected, int max)
{
    static char buf[16384];
    Reset(edit);
    memcpy(buf, text.c_str(), text.size() + 1);
    ImVec2 pos;
    const Ui ui = [&]
    {
        if (flags & ImGuiInputTextFlags_Multiline)
            ImGui::InputTextMultiline("##field", buf, capacity, ImVec2(500, 300), flags & ~ImGuiInputTextFlags_Multiline);
        else
            ImGui::InputText("##field", buf, capacity, flags);
        pos = LastItemCenter();
    };
    Frames(3, ui);
    const Result rc = Tap(pos, ui);
    const bool opens = max >= 0;
    Check(rc == 0 && g_Shown == (opens ? 1 : 0) && expected == buf && (!opens || (g_MaxLength == (u32)max && ImGui::GetActiveID() == 0)), name);
}

static std::string Repeat(const char* s, int count)
{
    std::string result;
    for (int i = 0; i < count; i++)
        result += s;
    return result;
}

static void TestTexts()
{
    TestText("empty field", "", 1024, 0, Append, "!", 0);
    TestText("500 units", Repeat("\u6F22", 500), 4096, 0, CutLast, Repeat("\u6F22", 499), 0);
    TestText("501 units, stays closed", Repeat("a", 501), 1024, 0, CutLast, Repeat("a", 501), -1);
    TestText("read-only, stays closed", "ab", 1024, ImGuiInputTextFlags_ReadOnly, Append, "ab", -1);
    TestText("cleared", "ab", 1024, 0, [](std::u16string) { return std::u16string(); }, "", 0);
    TestText("full field", Repeat("a", 31), 32, 0, Append, Repeat("a", 31), 31);
    TestText("too many bytes", "", 32, 0, [](std::u16string) { return std::u16string(20, u'\u6F22') + u"ab"; }, Repeat("\u6F22", 10), 31);

    const ImGuiInputTextFlags tabs = ImGuiInputTextFlags_AllowTabInput;
    TestText("multi-line with tabs", "a:\n\tb\n", 1024, tabs | ImGuiInputTextFlags_Multiline, Append, "a:\n\tb\n!", 0);
    TestText("tabs and arrows", "\t\u2192a\u2193\t", 1024, tabs, Append, "\t\u2192a\u2193\t!", 0);
    TestText("tabs become spaces without AllowTabInput", "\ta\tb", 1024, 0, Append, " a b!", 0);
}

// the first field is too long for the keyboard, so it's still active when the second one is tapped
static void TestNextField()
{
    Reset(Append);
    char first[1024], second[64] = "b";
    strcpy(first, Repeat("a", 600).c_str());
    ImVec2 first_pos, second_pos;
    const Ui ui = [&]
    {
        ImGui::InputText("##first", first, sizeof(first));
        first_pos = LastItemCenter();
        ImGui::InputText("##second", second, sizeof(second));
        second_pos = LastItemCenter();
    };
    Frames(3, ui);
    Tap(first_pos, ui);
    const bool stayed_closed = g_Shown == 0;
    Tap(second_pos, ui);
    Check(stayed_closed && g_Shown == 1 && strcmp(second, "b!") == 0, "from a field that is too long to another one");
}

static void TestErrors()
{
    char buf[64] = "x";
    ImVec2 pos;
    const Ui ui = [&] { ImGui::InputText("##field", buf, sizeof(buf)); pos = LastItemCenter(); };
    const auto run = [&](Result create, Result show)
    {
        Reset(Append);
        Frames(3, ui);
        g_CreateResult = create;
        g_ShowResult = show;
        return Tap(pos, ui);
    };
    const Result error = MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    Check(run(0, MAKERESULT(Module_Libnx, LibnxError_LibAppletBadExit)) == 0 && g_Shown == 1 && strcmp(buf, "x") == 0, "cancel");
    Check(run(error, 0) == error && g_Shown == 0 && strcmp(buf, "x") == 0, "error from swkbdCreate");
    Check(run(0, error) == error && g_Shown == 1 && strcmp(buf, "x") == 0, "error from swkbdShow");
}

// closes the keyboard with a press that is still held, over a button of the app
static void TestHeldPress(bool mouse)
{
    char buf[64] = "x";
    int clicks = 0;
    ImVec2 field_pos, button_pos;
    const auto press = [&](ImVec2 pos)
    {
        if (!mouse)
            return Touch(pos.x, pos.y);
        const s32 x = (s32)(pos.x * 1.5f), y = (s32)(pos.y * 1.5f);
        g_Pointer = { true, PadPointerSide_Right, x, y, 1, 0, 0, HidMouseButton_Left, 0 };
    };
    const auto release = [&] { g_Touch = {}; g_Pointer.buttons_cur = 0; };
    const Ui ui = [&]
    {
        ImGui::InputText("##field", buf, sizeof(buf));
        field_pos = LastItemCenter();
        clicks += ImGui::Button("Button", ImVec2(200, 100));
        button_pos = LastItemCenter();
    };
    Reset([&](std::u16string s) { press(button_pos); return s + u"!"; });
    Frames(3, ui);
    press(field_pos);
    Frames(4, ui);
    release();
    Frames(20, ui);
    release();
    Frames(20, ui);
    const bool ignored = clicks == 0 && g_Shown == 1 && strcmp(buf, "x!") == 0;
    press(button_pos);
    Frames(4, ui);
    release();
    Frames(4, ui);
    Check(ignored && clicks == 1, mouse ? "click held from the keyboard" : "touch held from the keyboard");
}

// opens a field in a popup with the gamepad. B is still held when the keyboard closes, and must not close the popup
static void TestHeldButton()
{
    char buf[64] = "x";
    bool open = true, visible = false;
    const Ui ui = [&]
    {
        if (open)
            ImGui::OpenPopup("popup");
        open = false;
        visible = ImGui::BeginPopup("popup");
        if (visible)
        {
            ImGui::InputText("##field", buf, sizeof(buf));
            ImGui::EndPopup();
        }
    };
    Reset([&](std::u16string s) { g_Buttons = HidNpadButton_B; return s + u"!"; });
    Frames(5, ui);
    g_Buttons = HidNpadButton_Down;
    Frames(3, ui);
    g_Buttons = 0;
    Frames(3, ui);
    g_Buttons = HidNpadButton_A;
    for (int i = 0; i < 100 && g_Shown == 0; i++)
        Frame(ui);
    Frames(10, ui);
    g_Buttons = 0;
    Frames(20, ui);
    Check(g_Shown == 1 && visible && strcmp(buf, "x!") == 0, "button held from the keyboard");
}

int main()
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    PadState pad;
    const ImGui_ImplOunce_InitInfo info = { nullptr, &pad, true, true };
    if (R_FAILED(ImGui_ImplOunce_Init(&info)))
        return 1;

    TestTexts();
    TestNextField();
    TestErrors();
    TestHeldPress(false);
    TestHeldPress(true);
    TestHeldButton();

    ImGui_ImplOunce_Shutdown();
    ImGui::DestroyContext();
    printf("%d failed\n", g_Failures);
    return g_Failures != 0;
}

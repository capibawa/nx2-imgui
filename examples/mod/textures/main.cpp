// lists the game's textures, and shows the selected one

#include "../../../src/common/list_search.h"
#include "imgui.h"
#include "nx2-imgui/links.h"
#include "nx2-imgui/mod.h"
#include "nx2-imgui/overlay.h"
#include "nx2-imgui/theme.h"
#include <algorithm>
#include <atomic>
#include <stdio.h>
#include <string.h>

struct Texture
{
    std::atomic<void*> Object; // nvn's, null if this is free
    int                Width, Height, Format, Target;
};

// the game makes and deletes them on many threads. these can't use malloc or wait for each other
static Texture           g_Textures[0x2000];
static std::atomic<int>  g_End, g_Changes;
static std::atomic<bool> g_IsFull;

static ImVector<int>   g_Shown; // that pass the filter, the largest first
static ImGuiTextFilter g_Filter;
static int             g_Count, g_Selected = -1; // all of them, and the one in the list
static void*           g_SelectedObject; // as another one can take its place
static bool            g_HasAlpha, g_IsFlipped;

// ---- the game's nvn

static struct
{
    void* (*DeviceGetProcAddress)(const void* device, const char* name);
    u8    (*TextureInitialize)(void* texture, const void* builder);
    void  (*TextureFinalize)(void* texture);
    int   (*TextureGetWidth)(const void* texture);
    int   (*TextureGetHeight)(const void* texture);
    int   (*TextureGetFormat)(const void* texture);
    int   (*TextureGetTarget)(const void* texture);
} g_Nvn;

enum { Target_2D = 1, Target_2DArray = 4, Target_Cubemap = 8, Target_CubemapArray = 9 };

static void Remove(const void* object)
{
    for (int i = 0; i < g_End; i++)
        if (g_Textures[i].Object == object)
        {
            g_Textures[i].Object = nullptr;
            g_Changes++;
        }
}

static void Add(void* object)
{
    const int target = g_Nvn.TextureGetTarget(object);
    // the others can't be shown
    if (target != Target_2D && target != Target_2DArray && target != Target_Cubemap && target != Target_CubemapArray)
        return;
    static char reserved;
    for (int i = 0; i < IM_ARRAYSIZE(g_Textures); i++)
    {
        Texture& texture = g_Textures[i];
        void* expected = nullptr;
        if (!texture.Object.compare_exchange_strong(expected, &reserved))
            continue;
        texture.Width = g_Nvn.TextureGetWidth(object);
        texture.Height = g_Nvn.TextureGetHeight(object);
        texture.Format = g_Nvn.TextureGetFormat(object);
        texture.Target = target;
        for (int end = g_End; end <= i && !g_End.compare_exchange_weak(end, i + 1);) {}
        texture.Object = object;
        g_Changes++;
        return;
    }
    g_IsFull = true;
}

static u8 OnTextureInitialize(void* texture, const void* builder)
{
    Remove(texture); // nvn also works if a game doesn't finalize the old one
    const u8 is_made = g_Nvn.TextureInitialize(texture, builder);
    if (is_made)
        Add(texture);
    return is_made;
}

static void OnTextureFinalize(void* texture)
{
    Remove(texture);
    g_Nvn.TextureFinalize(texture);
}

static void* OnDeviceGetProcAddress(const void* device, const char* name);

// the game gets ours instead of these. get finds other functions of nvn
template <typename F> static void* Replace(const char* name, void* function, F&& get)
{
    const auto set = [](auto& out, void* f) { out = (std::remove_reference_t<decltype(out)>)f; };
    if (function == nullptr)
        return nullptr;
    if (strcmp(name, "nvnDeviceGetProcAddress") == 0)
    {
        set(g_Nvn.DeviceGetProcAddress, function);
        return (void*)OnDeviceGetProcAddress;
    }
    if (strcmp(name, "nvnTextureInitialize") == 0)
    {
        set(g_Nvn.TextureGetWidth, get("nvnTextureGetWidth"));
        set(g_Nvn.TextureGetHeight, get("nvnTextureGetHeight"));
        set(g_Nvn.TextureGetFormat, get("nvnTextureGetFormat"));
        set(g_Nvn.TextureGetTarget, get("nvnTextureGetTarget"));
        set(g_Nvn.TextureInitialize, function);
        return (void*)OnTextureInitialize;
    }
    if (strcmp(name, "nvnTextureFinalize") == 0)
    {
        set(g_Nvn.TextureFinalize, function);
        return (void*)OnTextureFinalize;
    }
    return function;
}

static void* OnDeviceGetProcAddress(const void* device, const char* name)
{
    const auto get = [&](const char* n) { return g_Nvn.DeviceGetProcAddress(device, n); };
    return Replace(name, get(name), get);
}

static void* OnBootstrapLoader(const char* name);
static Link g_BootstrapLoader = { "nvnBootstrapLoader", (void*)OnBootstrapLoader };

static void* OnBootstrapLoader(const char* name)
{
    const auto get = [](const char* n) { return ((decltype(OnBootstrapLoader)*)g_BootstrapLoader.Original)(n); };
    return Replace(name, get(name), get);
}

// ---- windows

static const char* GetFormatName(int format)
{
    static const char* const first[] =
    {
        "None", "R8", "R8SN", "R8UI", "R8I", "R16F", "R16", "R16SN", "R16UI", "R16I", "R32F", "R32UI", "R32I", "RG8", "RG8SN", "RG8UI",
        "RG8I", "RG16F", "RG16", "RG16SN", "RG16UI", "RG16I", "RG32F", "RG32UI", "RG32I", "RGB8", "RGB8SN", "RGB8UI", "RGB8I", "RGB16F",
        "RGB16", "RGB16SN", "RGB16UI", "RGB16I", "RGB32F", "RGB32UI", "RGB32I", "RGBA8", "RGBA8SN", "RGBA8UI", "RGBA8I", "RGBA16F",
        "RGBA16", "RGBA16SN", "RGBA16UI", "RGBA16I", "RGBA32F", "RGBA32UI", "RGBA32I", "Stencil8", "Depth16", "Depth24", "Depth32F",
        "Depth24 Stencil8", "Depth32F Stencil8", "RGBX8 sRGB", "RGBA8 sRGB", "RGBA4", "RGB5", "RGB5A1", "RGB565", "RGB10A2", "RGB10A2UI",
        "R11G11B10F", "RGB9E5F", "BC1", "BC1 alpha", "BC2", "BC3", "BC1 sRGB", "BC1 alpha sRGB", "BC2 sRGB", "BC3 sRGB", "BC4", "BC4 SN",
        "BC5", "BC5 SN", "BC7", "BC7 sRGB", "BC6H", "BC6H U",
    };
    static_assert(IM_ARRAYSIZE(first) == 0x51);
    if (format < IM_ARRAYSIZE(first))
        return first[format];
    if (format >= 0x79 && format <= 0x94)
        return format < 0x87 ? "ASTC" : "ASTC sRGB";
    switch (format)
    {
        case 0x6D: return "RGBX8";
        case 0x71: return "RGBX16F";
        case 0x99: return "BGRX8";
        case 0x9A: return "BGRA8";
        case 0x9B: return "BGRX8 sRGB";
        case 0x9C: return "BGRA8 sRGB";
        default:   return "Other format";
    }
}

static void GetLabel(char (&out)[64], const Texture& texture)
{
    const char* kind = texture.Target == Target_2D ? "" : texture.Target == Target_2DArray ? ", array" : ", cubemap";
    snprintf(out, sizeof(out), "%4d x %4d  %s%s", texture.Width, texture.Height, GetFormatName(texture.Format), kind);
}

static void UpdateShown()
{
    static int sizes[IM_ARRAYSIZE(g_Textures)]; // the game can change them while this sorts
    g_Shown.clear();
    g_Count = 0;
    for (int i = 0; i < g_End; i++)
    {
        if (g_Textures[i].Object == nullptr)
            continue;
        g_Count++;
        char label[64];
        GetLabel(label, g_Textures[i]);
        if (g_Filter.PassFilter(label))
        {
            g_Shown.push_back(i);
            sizes[i] = g_Textures[i].Width * g_Textures[i].Height;
        }
    }
    std::sort(g_Shown.begin(), g_Shown.end(), [](int a, int b)
    {
        return sizes[a] != sizes[b] ? sizes[a] > sizes[b] : a < b;
    });
}

static void DrawList()
{
    ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, Theme::ControlHeight - ImGui::GetFontSize());
    ImGuiListClipper clipper;
    clipper.Begin(g_Shown.Size);
    while (clipper.Step())
        for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++)
        {
            const int i = g_Shown[row];
            void* object = g_Textures[i].Object;
            char label[64];
            GetLabel(label, g_Textures[i]);
            ImGui::PushID(i);
            // moving through the list is enough
            if (Theme::ListItem(label, ImVec2(), i == g_Selected && object == g_SelectedObject, true))
            {
                g_Selected = i;
                g_SelectedObject = object;
            }
            ImGui::PopID();
        }
    ImGui::PopStyleVar();
}

// null if the game deleted it. it may not tell nvn, and use the memory for something else
static const Texture* GetSelected()
{
    if (g_Selected < 0)
        return nullptr;
    const Texture& texture = g_Textures[g_Selected];
    MemoryInfo region;
    u32 page;
    if (g_SelectedObject == nullptr || texture.Object != g_SelectedObject ||
        R_FAILED(svcQueryMemory(&region, &page, (u64)g_SelectedObject)) || (region.perm & Perm_R) == 0)
        return nullptr;
    const bool is_same = g_Nvn.TextureGetWidth(g_SelectedObject) == texture.Width && g_Nvn.TextureGetHeight(g_SelectedObject) == texture.Height &&
                         g_Nvn.TextureGetFormat(g_SelectedObject) == texture.Format && g_Nvn.TextureGetTarget(g_SelectedObject) == texture.Target;
    return is_same ? &texture : nullptr;
}

// as large as it fits
static ImVec2 GetShownSize(const Texture& texture, ImVec2 space)
{
    const float scale = std::min(space.x / texture.Width, space.y / texture.Height);
    return ImVec2(texture.Width * scale, texture.Height * scale);
}

static void DrawTexture(ImVec2 size)
{
    ImGui::Image(g_HasAlpha ? g_SelectedObject : Mod_WithoutAlpha(g_SelectedObject), size, ImVec2(0, g_IsFlipped), ImVec2(1, !g_IsFlipped));
}

static void DrawMenu()
{
    ImGui::SetNextWindowPos(ImVec2(16, 16), ImGuiCond_Once);
    Theme::Push();
    Theme::BeginWindow("Textures");
    static constexpr float list_width = 380, height = 400;
    static int changes = -1;
    if (ListSearch_DrawFilter(g_Filter, "Filter, such as 1920 or depth", list_width) || changes != g_Changes)
    {
        changes = g_Changes;
        UpdateShown();
    }
    ImGui::SameLine();
    static constexpr float space = 2 * Theme::Gap; // or a name is as close to the previous switch as to its own
    Theme::Switch("Alpha", &g_HasAlpha);
    ImGui::SameLine(0, space);
    Theme::Switch("Upside down", &g_IsFlipped);
    ImGui::SameLine(0, space);
    bool is_shown = Overlay_IsHudShown();
    if (Theme::Switch("Keep on screen", &is_shown))
        Overlay_SetHudShown(is_shown);

    ImGui::BeginChild("list", ImVec2(list_width, height), ImGuiChildFlags_FrameStyle);
    DrawList();
    if (g_Shown.empty())
        ImGui::TextDisabled(g_Filter.IsActive() ? "Nothing found" : "No textures yet");
    ImGui::EndChild();
    ImGui::SetItemDefaultFocus();
    ImGui::SameLine();
    ImGui::BeginChild("texture", ImVec2(580, height), ImGuiChildFlags_FrameStyle);
    if (const Texture* texture = GetSelected())
    {
        const ImVec2 pos = ImGui::GetCursorPos(), space = ImGui::GetContentRegionAvail(), size = GetShownSize(*texture, space);
        ImGui::SetCursorPos(ImVec2(pos.x + (space.x - size.x) / 2, pos.y + (space.y - size.y) / 2));
        DrawTexture(size);
    }
    else
        ImGui::TextDisabled(g_Selected < 0 ? "Select a texture in the list" : "The game deleted this texture");
    ImGui::EndChild();
    char text[64];
    const char* end = g_IsFull ? ", no space for more" : "";
    if (g_Filter.IsActive())
        snprintf(text, sizeof(text), "%d of %d textures%s", g_Shown.Size, g_Count, end);
    else
        snprintf(text, sizeof(text), "%d texture%s%s", g_Count, g_Count == 1 ? "" : "s", end);
    Theme::SmallHint(text);
    ImGui::End();
    Theme::Pop();
}

static void DrawHud()
{
    const Texture* texture = GetSelected();
    if (texture == nullptr)
        return;
    Theme::BeginHud("Texture hud", 1, 1);
    DrawTexture(GetShownSize(*texture, ImVec2(320, 180)));
    ImGui::End();
}

int main()
{
    Overlay_SetHudShown(false);
    const Result rc = Overlay_Run({ .OnDrawMenu = DrawMenu, .OnDrawHud = DrawHud });
    // after it, so that the textures of our windows aren't in the list
    if (R_SUCCEEDED(rc))
        Links_Replace(&g_BootstrapLoader, 1, true);
    return rc;
}

#include "picture.h"
#include "imgui_internal.h"
#include <algorithm>
#include <initializer_list>
#include <string.h>

static bool IsImage(const ImTextureData* tex) { return tex->Format == ImTextureFormat_RGBA32; }
static uint32_t GetId(const ImTextureData* tex) { return ((uint32_t)tex->UniqueID + 1) | (IsImage(tex) ? PictureImageBit : 0); }

// new images are sent in pieces, or they'd need a lot of memory at once. this is how many rows the overlay has
static int GetSentRows(const ImTextureData* tex) { return (int)(intptr_t)tex->BackendUserData; }
static void SetSentRows(ImTextureData* tex, int rows) { tex->BackendUserData = (void*)(intptr_t)rows; }

static bool GetTextureChange(const ImTextureData* tex, PictureTexture* out)
{
    *out = { GetId(tex), tex->Width, tex->Height };
    if (tex->Status == ImTextureStatus_WantDestroy && tex->UnusedFrames > 0)
    {
        out->Width = out->Height = 0;
        return true;
    }
    if (tex->Status != ImTextureStatus_WantCreate && tex->Status != ImTextureStatus_WantUpdates)
        return false;
    // UsedRect misses the glyphs that were copied from a smaller texture
    const ImTextureRect all = { 0, 0, (unsigned short)tex->Width, (unsigned short)tex->Height };
    const ImTextureRect& rect = tex->Status == ImTextureStatus_WantCreate ? all : tex->UpdateRect;
    out->X = rect.x;
    out->Y = rect.y;
    out->W = rect.w;
    out->H = rect.h;
    return true;
}

static size_t SizeOf(const PictureTexture& change) { return sizeof(change) + Picture_Align((size_t)change.W * change.H * Picture_GetPixelSize(change.Id)); }

// calls add for each texture that changed, and returns the size with them. new images are last: they get what is
// left of the capacity, and the ones they replace are gone by then
template <typename F>
static size_t ForEachChange(size_t size, size_t capacity, F&& add)
{
    for (const bool new_images : { false, true })
        for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
        {
            PictureTexture change;
            if ((IsImage(tex) && tex->Status == ImTextureStatus_WantCreate) != new_images || !GetTextureChange(tex, &change))
                continue;
            if (new_images)
            {
                if (tex->Pixels == nullptr)
                    continue; // it was destroyed before all of it was sent
                const size_t used = size + sizeof(change), left = used < capacity ? capacity - used : 0;
                change.Y = GetSentRows(tex);
                change.H = (int)std::min<size_t>(left / tex->GetPitch(), tex->Height - change.Y);
                if (change.H == 0)
                    continue;
            }
            size += SizeOf(change);
            add(tex, change);
        }
    return size;
}

// ---- which commands are from the hud

struct HudPart
{
    const ImDrawList* List;
    unsigned int      IdxCount; // the menu can go on in the same list
};

static struct
{
    const ImGuiContext* Context;
    int                 Frame;
    ImVector<HudPart>   Parts;
} g_Hud;

void Picture_Split(ImDrawList* list)
{
    if (!list->IdxBuffer.empty())
        list->AddCallback([](const ImDrawList*, const ImDrawCmd*) {}, nullptr);
}

void Picture_EndHud()
{
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    g_Hud.Context = &g;
    g_Hud.Frame = g.FrameCount;
    g_Hud.Parts.resize(0);
    for (const ImGuiWindow* window : g.Windows)
        if (window->Active)
            g_Hud.Parts.push_back({ window->DrawList, UINT_MAX });
    for (ImDrawList* list : { ImGui::GetBackgroundDrawList(), ImGui::GetForegroundDrawList() })
    {
        Picture_Split(list);
        g_Hud.Parts.push_back({ list, (unsigned int)list->IdxBuffer.Size });
    }
}

static bool HasHudAndMenu() { return g_Hud.Context == ImGui::GetCurrentContext() && g_Hud.Frame == ImGui::GetFrameCount(); }

static bool IsFromMenu(const ImDrawList* list, const ImDrawCmd& cmd)
{
    for (const HudPart& part : g_Hud.Parts)
        if (part.List == list)
            return cmd.IdxOffset >= part.IdxCount;
    return true;
}

// ----

static size_t Measure(PictureHeader* out, size_t capacity)
{
    PictureHeader header = {};
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
    {
        for (const ImDrawCmd& cmd : list->CmdBuffer)
            header.CmdCount += cmd.UserCallback == nullptr;
        header.VtxCount += list->VtxBuffer.Size;
        header.IdxCount += list->IdxBuffer.Size;
    }
    size_t size = sizeof(header) + header.CmdCount * sizeof(PictureCmd) + header.VtxCount * sizeof(ImDrawVert) + Picture_Align(header.IdxCount * sizeof(ImDrawIdx));
    if (HasHudAndMenu())
        size += Picture_Align(header.CmdCount);
    size = ForEachChange(size, capacity, [&](ImTextureData*, const PictureTexture&) { header.TextureCount++; });
    *out = header;
    return size;
}

size_t Picture_GetSize(size_t capacity)
{
    PictureHeader header;
    return Measure(&header, capacity);
}

// of a texture that this picture had a change for
static void SetSent(ImTextureData* tex, const PictureTexture& change)
{
    const bool is_gone = change.Width == 0, is_part = !is_gone && tex->Status == ImTextureStatus_WantCreate && change.Y + change.H < change.Height;
    SetSentRows(tex, is_part ? change.Y + change.H : 0);
    tex->SetTexID(is_gone ? ImTextureID_Invalid : GetId(tex));
    if (!is_part)
        tex->SetStatus(is_gone ? ImTextureStatus_Destroyed : ImTextureStatus_OK);
}

// 0 for nothing, until all of an image was sent
static uint32_t GetTextureOf(const ImDrawCmd& cmd)
{
    const ImTextureData* tex = cmd.TexRef._TexData;
    return tex != nullptr && tex->Status == ImTextureStatus_OK ? GetId(tex) : 0;
}

static bool IsNewImage(const ImTextureData* tex) { return IsImage(tex) && tex->Status == ImTextureStatus_WantCreate && tex->Pixels != nullptr; }

size_t Picture_Write(void* out, size_t capacity, bool* has_more_images)
{
    const ImDrawData* draw_data = ImGui::GetDrawData();
    PictureHeader header;
    const size_t size = Measure(&header, capacity);
    if (size > capacity)
        return 0;
    char* p = (char*)out;
    const auto add = [&](const void* data, size_t bytes) { memcpy(p, data, bytes); p += bytes; };
    add(&header, sizeof(header));
    char* const cmds = p;
    p += header.CmdCount * sizeof(PictureCmd);
    for (const ImDrawList* list : draw_data->CmdLists)
        add(list->VtxBuffer.Data, list->VtxBuffer.size_in_bytes());
    for (const ImDrawList* list : draw_data->CmdLists)
        add(list->IdxBuffer.Data, list->IdxBuffer.size_in_bytes());
    p = (char*)out + Picture_Align(p - (char*)out);
    const size_t marks_size = HasHudAndMenu() ? Picture_Align(header.CmdCount) : 0;
    bool has_new = false;
    ForEachChange(p - (char*)out + marks_size, capacity, [&](ImTextureData* tex, const PictureTexture& change)
    {
        has_new |= IsNewImage(tex);
        char* next = p + SizeOf(change);
        add(&change, sizeof(change));
        for (int y = 0; y < change.H; y++)
            add(tex->GetPixelsAt(change.X, change.Y + y), (size_t)change.W * Picture_GetPixelSize(change.Id));
        p = next;
        SetSent(tex, change);
    });
    if (has_more_images != nullptr)
    {
        const auto& textures = ImGui::GetPlatformIO().Textures;
        *has_more_images = has_new && std::any_of(textures.begin(), textures.end(), IsNewImage);
    }

    if (marks_size != 0)
    {
        memset(p, 0, marks_size);
        for (const ImDrawList* list : draw_data->CmdLists)
            for (const ImDrawCmd& cmd : list->CmdBuffer)
                if (cmd.UserCallback == nullptr)
                    *p++ = IsFromMenu(list, cmd);
    }

    // now it's known which images are complete
    p = cmds;
    uint32_t vtx_offset = 0, idx_offset = 0;
    for (const ImDrawList* list : draw_data->CmdLists)
    {
        for (const ImDrawCmd& cmd : list->CmdBuffer)
        {
            if (cmd.UserCallback != nullptr)
                continue;
            const PictureCmd copy = { cmd.ClipRect, GetTextureOf(cmd), vtx_offset + cmd.VtxOffset, idx_offset + cmd.IdxOffset, cmd.ElemCount };
            add(&copy, sizeof(copy));
        }
        vtx_offset += list->VtxBuffer.Size;
        idx_offset += list->IdxBuffer.Size;
    }
    return size;
}

void Picture_SendAgain(uint32_t image_id)
{
    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
        if (GetId(tex) == image_id && !tex->WantDestroyNextFrame)
        {
            // it keeps its id, or the overlay wouldn't be told when it's destroyed
            SetSentRows(tex, 0);
            tex->SetStatus(ImTextureStatus_WantCreate);
        }
}

size_t Picture_WriteDestroyed(void* out)
{
    PictureHeader header = {};
    char* p = (char*)out + sizeof(header);
    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
    {
        if (!IsImage(tex) || !tex->WantDestroyNextFrame || tex->TexID == ImTextureID_Invalid)
            continue;
        const PictureTexture gone = { GetId(tex) };
        memcpy(p, &gone, sizeof(gone));
        p += sizeof(gone);
        header.TextureCount++;
        SetSent(tex, gone);
    }
    memcpy(out, &header, sizeof(header));
    return header.TextureCount != 0 ? p - (char*)out : 0;
}

void Picture_ResetTextures()
{
    // imgui wants them created again
    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
    {
        SetSentRows(tex, 0);
        if (tex->Status == ImTextureStatus_OK || tex->Status == ImTextureStatus_WantUpdates)
        {
            tex->SetTexID(ImTextureID_Invalid);
            tex->SetStatus(ImTextureStatus_Destroyed);
        }
    }
}

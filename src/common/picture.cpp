#include "picture.h"
#include <string.h>

static bool GetTextureChange(const ImTextureData* tex, PictureTexture* out)
{
    *out = { (uint32_t)tex->UniqueID + 1, tex->Width, tex->Height };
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

static size_t SizeOf(const PictureTexture& change) { return sizeof(change) + Picture_Align((size_t)change.W * change.H); }

static size_t Measure(PictureHeader* out)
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
    PictureTexture change;
    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
        if (GetTextureChange(tex, &change))
        {
            header.TextureCount++;
            size += SizeOf(change);
        }
    *out = header;
    return size;
}

size_t Picture_GetSize()
{
    PictureHeader header;
    return Measure(&header);
}

size_t Picture_Write(void* out, size_t capacity)
{
    const ImDrawData* draw_data = ImGui::GetDrawData();
    PictureHeader header;
    const size_t size = Measure(&header);
    if (size > capacity)
        return 0;
    PictureTexture change;
    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
        if (tex->Status == ImTextureStatus_WantCreate)
            tex->SetTexID((ImTextureID)tex->UniqueID + 1);

    char* p = (char*)out;
    const auto add = [&](const void* data, size_t bytes) { memcpy(p, data, bytes); p += bytes; };
    add(&header, sizeof(header));
    uint32_t vtx_offset = 0, idx_offset = 0;
    for (const ImDrawList* list : draw_data->CmdLists)
    {
        for (const ImDrawCmd& cmd : list->CmdBuffer)
        {
            if (cmd.UserCallback != nullptr)
                continue;
            const PictureCmd copy = { cmd.ClipRect, (uint32_t)cmd.GetTexID(), vtx_offset + cmd.VtxOffset, idx_offset + cmd.IdxOffset, cmd.ElemCount };
            add(&copy, sizeof(copy));
        }
        vtx_offset += list->VtxBuffer.Size;
        idx_offset += list->IdxBuffer.Size;
    }
    for (const ImDrawList* list : draw_data->CmdLists)
        add(list->VtxBuffer.Data, list->VtxBuffer.size_in_bytes());
    for (const ImDrawList* list : draw_data->CmdLists)
        add(list->IdxBuffer.Data, list->IdxBuffer.size_in_bytes());
    p = (char*)out + Picture_Align(p - (char*)out);

    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
    {
        if (!GetTextureChange(tex, &change))
            continue;
        char* next = p + SizeOf(change);
        add(&change, sizeof(change));
        for (int y = 0; y < change.H; y++)
            add(tex->GetPixelsAt(change.X, change.Y + y), change.W);
        p = next;
        if (change.Width == 0)
            tex->SetTexID(ImTextureID_Invalid);
        tex->SetStatus(change.Width == 0 ? ImTextureStatus_Destroyed : ImTextureStatus_OK);
    }
    return size;
}

void Picture_ResetTextures()
{
    // imgui wants them created again
    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
        if (tex->Status == ImTextureStatus_OK || tex->Status == ImTextureStatus_WantUpdates)
        {
            tex->SetTexID(ImTextureID_Invalid);
            tex->SetStatus(ImTextureStatus_Destroyed);
        }
}

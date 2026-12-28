// a picture that a plugin drew, and its textures. a broken one must not do any harm here
#pragma once
#include "../common/picture.h"
#include "../common/raster.h"
#include <string.h>

struct PluginPicture
{
    // copies it first, so that the plugin can't change it anymore. returns what is wrong, or null
    const char* Read(const void* picture, size_t size);
    bool        IsSame(const void* picture, size_t size) const { return size == Size && memcmp(Data, picture, size) == 0; }
    void        Clear();
    RasterScene GetScene() const { return { Batches, BatchCount }; }

private:
    static constexpr int MaxTextures = 8;

    const char* ReadTextures(const char* p, const char* end, uint32_t count);
    const char* ReadCommands(const PictureCmd* cmds, const ImDrawVert* vtx, const ImDrawIdx* idx, const PictureHeader& header);

    struct Texture
    {
        uint32_t      PluginId; // 0 for none
        RasterTexture Raster;
    };
    Texture* FindTexture(uint32_t plugin_id);

    char*        Data;
    size_t       Size, Capacity;
    RasterBatch* Batches;
    int          BatchCount, BatchCapacity;
    Texture      Textures[MaxTextures];
};

// a picture that a plugin drew, and its textures. a broken one must not do any harm here
#pragma once
#include "../common/picture.h"
#include "../common/raster.h"
#include <string.h>

static constexpr uint8_t PictureLayer_Hud = 0, PictureLayer_Menu = 1;

struct PluginPicture
{
    // copies it first, so that the plugin can't change it anymore. returns what is wrong, or null
    const char* Read(const void* picture, size_t size);
    bool        MissesImage() const; // there was no memory for it. everything else is still shown
    // tries again to get memory for one. returns its id, the plugin has to send it again, or 0
    uint32_t    FindMemoryForImage();
    bool        IsSame(const void* picture, size_t size) const { return size == Size && memcmp(Data, picture, size) == 0; }
    void        Clear();
    // PictureLayer_Menu if it's from the menu, but only if the picture says that. see HasMarks
    RasterScene GetScene() const { return { Batches, BatchCount }; }
    // it has a hud and a menu, and tells them apart. pictures of older plugins don't
    bool        HasMarks() const { return Marks != nullptr; }
    // a texture that was drawn before is still there
    bool        HasTexture(const RasterTexture& texture) const;

private:
    // the font has a few. images that were just replaced are still here when the new ones arrive
    static constexpr int    MaxTextures = 8 + 2 * PictureMaxImages;
    static constexpr size_t MaxTexturesSize = 8 * RasterMaxTextureSize * RasterMaxTextureSize + 2 * PictureMaxImagesSize;

    const char* ReadTextures(const char*& p, const char* end, uint32_t count);
    const char* ReadCommands(const PictureCmd* cmds, const ImDrawVert* vtx, const ImDrawIdx* idx, const PictureHeader& header);

    struct Texture
    {
        uint32_t      PluginId; // 0 for none
        RasterTexture Raster;
    };
    Texture* FindTexture(uint32_t plugin_id);
    size_t   GetTexturesSize() const;

    char*        Data;
    size_t       Size, Capacity;
    const char*  Marks; // in Data, or null
    RasterBatch* Batches;
    int          BatchCount, BatchCapacity;
    Texture      Textures[MaxTextures];
};

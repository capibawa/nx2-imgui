// dear imgui demo

#include "../common/app.h"

// imgui's font with the system fonts for characters that it doesn't have, and those as a font of their own.
// the plugin demo has the same
static Result AddFonts()
{
    static constexpr ImWchar symbols[] = { 0x2000, 0xFFFF, 0 }, wrong[] = { u'Ó', u'Ó', 0 };
    ImFontAtlas* fonts = ImGui::GetIO().Fonts;
    ImFontConfig config;
    config.SizePixels = 20.0f;
    config.PixelSnapH = true;
    config.GlyphExcludeRanges = wrong; // imgui's doesn't have the accent
    ImFont* imgui_font = fonts->AddFontDefaultVector(&config);
    const Result rc = ImGui_ImplOunce_AddSharedFonts(18.0f);
    if (R_FAILED(rc))
        return rc;
    const ImFont* shared_font = fonts->Fonts.back();
    config.FontDataOwnedByAtlas = false;
    config.MergeMode = true;
    config.DstFont = imgui_font;
    // the system's letters are larger than imgui's and a bit higher, so that a small ś looks like a capital one
    ImFontConfig letters = config;
    letters.GlyphExcludeRanges = symbols;
    letters.ExtraSizeScale = 0.8f;
    letters.GlyphOffset = imgui_font->Sources[0]->GlyphOffset;
    const ImFontConfig* standard = shared_font->Sources[0];
    fonts->AddFontFromMemoryTTF(standard->FontData, standard->FontDataSize, letters.SizePixels, &letters);
    config.SizePixels = 0.0f;
    config.GlyphExcludeRanges = nullptr;
    for (int i = 0; i < shared_font->Sources.Size; i++)
    {
        const ImFontConfig* source = shared_font->Sources[i];
        fonts->AddFontFromMemoryTTF(source->FontData, source->FontDataSize, 0.0f, &config);
    }
    return 0;
}

int main(int, char**)
{
    App app;
    app.Create();
    App::Check(AddFonts());
    while (app.BeginFrame())
    {
        ImGui::ShowDemoWindow();
        app.EndFrame();
    }
    app.Destroy();
    return 0;
}

// loads shaders as uam2 writes them, and checks how they are described for nvn

#include "nx2-imgui/nvn_shader.h"
#include "../../examples/mod/vignette/shaders.h"
#include "../check.h"
#include <algorithm>
#include <string>

// a .dksh file, with the values that differ between shaders
struct File
{
    uint32_t Magic = 0x48534B44, HeaderSize = 24, CodeAt = 0x100, CodeSize = 0x100, ProgramAt = 24, ProgramCount = 1;
    uint32_t Stage = 1, Entry = 0, RegisterCount = 24, ConstantsAt = 0, ConstantsSize = 0, ScratchSize = 0;
    uint8_t  HasTable = 0, HasEarlyTests = 0, HasPostDepthCoverage = 0, IsPerSample = 0;
    uint32_t Table[4] = {}, Unknown = 0x087F6080;
    uint16_t WritesDepth = 0;
    uint8_t  Padding[0xB6] = {};
    uint32_t Code[0x40] = {};
};
static_assert(offsetof(File, Code) == 0x100);

static char g_Memory[0x1000];

static std::string Load(const File& file, NvnShaderControl* out)
{
    const char* error = LoadNvnShader(out, g_Memory, (const unsigned char*)&file);
    return error != nullptr ? error : "";
}

static void TestRealShaders()
{
    NvnShaderControl control;
    Check(LoadNvnShader(&control, g_Memory, vignette_vsh_dksh) == nullptr && control.Stage == 0 && control.ColorTargets == 0, "loads a vertex shader");
    Check(LoadNvnShader(&control, g_Memory, vignette_fsh_dksh) == nullptr && control.Stage == 1 && control.ColorTargets == 1, "loads a fragment shader");
    Check(memcmp(g_Memory, vignette_fsh_dksh + 0x100, control.TotalSize) == 0 && control.TotalSize == sizeof(vignette_fsh_dksh) - 0x100, "copies all of its code");
    float constants[64];
    Check(control.ConstantsSize == sizeof(constants) && control.CodeEnd == control.ConstantsStart, "knows where its constants are");
    memcpy(constants, g_Memory + control.ConstantsStart, sizeof(constants));
    std::sort(constants, constants + 64);
    bool is_table = true;
    for (int i = 0; i < 64; i++)
        is_table &= constants[i] == i;
    Check(is_table, "which are the table in the shader");
}

static void TestValues()
{
    NvnShaderControl control;
    File file;
    file.Code[0x12] = 0xF0010F; // the first, third and sixth target
    file.ScratchSize = 0x400;
    file.IsPerSample = 1;
    memset((void*)&control, 0xFF, sizeof(control));
    Check(Load(file, &control).empty() && control.ColorTargets == 3, "counts the color targets");
    Check(control.ScratchSize == 0x400 && control.RegisterCount == 24 && control.IsPerSample == 1, "tells nvn what the shader needs");
    Check(control.CodeEnd == 0x100 && control.ConstantsStart == 0x100 && control.ConstantsSize == 0, "a shader without constants has none");
    Check(control.Unused34 == 0 && control.UnusedCC == 0 && control.Newer[1] == 0, "the rest is 0");
    file.Stage = 0;
    Check(Load(file, &control).empty() && control.ColorTargets == 0 && control.IsPerSample == 0, "vertex shaders have no targets");
}

static void TestErrors()
{
    const auto fails = [](auto change, const char* error)
    {
        File file;
        change(file);
        NvnShaderControl control;
        std::fill_n(g_Memory, sizeof(g_Memory), 0x55);
        return Load(file, &control).find(error) != std::string::npos && g_Memory[0] == 0x55;
    };
    Check(fails([](File& f) { f.Magic = 0; }, ".dksh"), "refuses other files");
    Check(fails([](File& f) { f.Entry = 0x30; }, "uam2"), "and shaders for switch 1");
    Check(fails([](File& f) { f.Stage = 5; }, "only vertex and fragment"), "and compute shaders");
    Check(fails([](File& f) { f.WritesDepth = 0x11; }, "gl_FragDepth"), "and shaders that write the depth");
    Check(fails([](File& f) { f.HasEarlyTests = 1; }, "early_fragment_tests"), "or test it early");
    Check(fails([](File& f) { f.HasPostDepthCoverage = 1; }, "post_depth_coverage"), "or want its coverage");
}

int main()
{
    TestRealShaders();
    TestValues();
    TestErrors();
    return CheckResult();
}

// draws a cube with drako3d, below the windows of imgui

#include "../common/app.h"
#include "nx2-imgui/theme.h"
#include "shaders.h" // the .glsl files, compiled with make shaders. see the Dockerfile
#include <math.h>

// the same as in cube_vsh.glsl
struct Uniforms
{
    ImVec4 Color;
    ImVec2 Turn;
    float  Size, Aspect;
};

struct Shader
{
    dk::UniqueMemBlock Mem;
    dk::Shader         Code;

    void Create(App& app, const void* code, uint32_t size)
    {
        Mem = app.CreateMem(size + DK_SHADER_CODE_UNUSABLE_SIZE, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code);
        memcpy(Mem.getCpuAddr(), code, size);
        dk::ShaderMaker{Mem, 0}.initialize(Code);
    }
};

struct Cube
{
    Shader             Vertex, Fragment;
    dk::UniqueMemBlock UniformMem;

    void Create(App& app)
    {
        Vertex.Create(app, cube_vsh_dksh, sizeof(cube_vsh_dksh));
        Fragment.Create(app, cube_fsh_dksh, sizeof(cube_fsh_dksh));
        UniformMem = app.CreateMem(sizeof(Uniforms), DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
    }

    // imgui changes all of this state, so it's set for each frame
    void Draw(dk::CmdBuf cmdbuf, const Uniforms& uniforms, uint32_t width, uint32_t height)
    {
        const DkGpuAddr address = UniformMem.getGpuAddr();
        cmdbuf.pushConstants(address, DK_UNIFORM_BUF_ALIGNMENT, 0, sizeof(uniforms), &uniforms);
        cmdbuf.bindUniformBuffer(DkStage_Vertex, 0, address, DK_UNIFORM_BUF_ALIGNMENT);
        cmdbuf.bindShaders(DkStageFlag_GraphicsMask, { &Vertex.Code, &Fragment.Code });
        cmdbuf.bindVtxAttribState({}); // the shader has the corners
        cmdbuf.bindRasterizerState(dk::RasterizerState{});
        cmdbuf.bindDepthStencilState(dk::DepthStencilState{}.setDepthTestEnable(false).setDepthWriteEnable(false));
        cmdbuf.bindColorState(dk::ColorState{});
        cmdbuf.bindColorWriteState(dk::ColorWriteState{});
        cmdbuf.setViewports(0, DkViewport{ 0, 0, (float)width, (float)height, 0, 1 });
        cmdbuf.draw(DkPrimitive_Triangles, 36, 1, 0, 0);
    }
};

int main(int, char**)
{
    App app;
    app.Create();
    Cube cube;
    cube.Create(app);

    Uniforms uniforms = { ImVec4(0.2f, 0.5f, 0.9f, 1), ImVec2(0, 0), 1, 1 };
    float speed = 1, tilt = 30;
    while (app.BeginFrame())
    {
        Theme::Push();
        ImGui::SetNextWindowPos(ImVec2(40, 40), ImGuiCond_Once);
        Theme::BeginWindow("Scene");
        Theme::Settings rows(400);
        static constexpr float color_width = Theme::Settings::TrackWidth + Theme::Settings::NumberWidth;
        rows.Controls("Color", color_width, [&]
        {
            ImGui::SetNextItemWidth(color_width);
            ImGui::ColorEdit3("##Color", &uniforms.Color.x);
        });
        rows.Slider("Size", &uniforms.Size, 0.2f, 2, "%.2f");
        rows.Slider("Speed", &speed, 0, 5, "%.2f");
        rows.Slider("Tilt", &tilt, -90, 90, "%4.0f");
        ImGui::End();
        Theme::Pop();

        uniforms.Turn.x = tilt * (float)M_PI / 180;
        uniforms.Turn.y = fmodf(uniforms.Turn.y + speed * ImGui::GetIO().DeltaTime, 2 * (float)M_PI);
        uniforms.Aspect = (float)app.Chain.Width / app.Chain.Height;
        app.EndFrame([&] { cube.Draw(app.CmdBuf, uniforms, app.Chain.Width, app.Chain.Height); });
    }

    app.Destroy(); // the cube is freed after this, when the gpu doesn't use it anymore
    return 0;
}

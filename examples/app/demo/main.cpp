// dear imgui demo

#include "../common/app.h"

int main(int, char**)
{
    App app;
    app.Create();
    while (app.BeginFrame())
    {
        ImGui::ShowDemoWindow();
        app.EndFrame();
    }
    app.Destroy();
    return 0;
}

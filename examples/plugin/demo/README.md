# Demo

This is Dear ImGui's own demo, `ImGui::ShowDemoWindow()`, running as a plugin. You can use it to see what works, or take [its code](main.cpp) as a start for your own plugin. [ImGui in a plugin](../../../docs/plugins.md) explains the rest.

![Trying out widgets in the demo plugin](../../../docs/demo-plugin.webp)

To install it and open the menu, see [Installing](../../../README.md#installing).

If you press "Stop" in the window "nx2-imgui overlay", the plugin calls `Overlay_Stop()`. It starts again when kaiHEN restarts.

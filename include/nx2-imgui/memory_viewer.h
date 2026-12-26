// a window that shows and changes the game's memory, for mods. call these from DrawMenu
#pragma once

// place it with ImGui::SetNextWindowPos(), like other windows. it's 732x620
void MemoryViewer_Draw();
// goes to this address, for example to an object of the game. the window doesn't have to be shown yet
void MemoryViewer_GoTo(const void* address);

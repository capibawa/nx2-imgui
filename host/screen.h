// a transparent layer on top of games, drawn by the cpu
#pragma once
#include <switch.h>

static constexpr int ScreenBufferCount = 2;

struct ScreenBuffer
{
    u32* Pixels; // rgba8, alpha not premultiplied
    int  Width, Height;
    int  Stride; // in pixels
    int  Index;
};

// the buffers start out transparent
Result Screen_Open(int width, int height);
void   Screen_Close();

// the next one to draw. false while the display still reads it
bool   Screen_GetBuffer(ScreenBuffer* out);
// flush the buffer first
Result Screen_Present();

// call it again when the program behind the layer changes
Result Screen_Show(u64 behind_pid);
void   Screen_Hide();

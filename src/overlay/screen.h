// a transparent layer on top of games, drawn by the cpu
#pragma once
#include <switch.h>

static constexpr int ScreenWidth = 1920, ScreenHeight = 1080;
static constexpr int ScreenBufferCount = 2;
static constexpr int ScreenStripHeight = 128;

struct ScreenBuffer
{
    u32* Pixels; // rgba8, alpha not premultiplied. only one strip, the same for all buffers
    int  Index;
};

// takes the memory for the buffers, so that opening can't fail for that later
Result Screen_Init();
// the buffers start out transparent
Result Screen_Open();
void   Screen_Close();

// the next one to draw. false while the display still reads it
bool   Screen_GetBuffer(ScreenBuffer* out);
// copies pixels of the strip that y0 is in to the buffer. x has to be a multiple of 16, y of 8
void   Screen_Copy(int x0, int y0, int x1, int y1);
Result Screen_Present();

// call it again when the program behind the layer changes
Result Screen_Show(u64 behind_pid);
void   Screen_Hide();

// a transparent layer on top of games and the console's own ui, drawn by the cpu
#pragma once
#include <switch.h>

static constexpr int ScreenWidth = 1920, ScreenHeight = 1080;
static constexpr int ScreenBufferCount = 2;
static constexpr int ScreenStripHeight = 64, ScreenStripCount = 2, ScreenLayerHeight = 32;

// a part of the picture. each thread that draws needs its own
struct ScreenStrip
{
    u32* Pixels; // rgba8, alpha not premultiplied
    u32* Layer;  // ScreenLayerHeight rows, for what isn't solid while it fades
    // what Screen_Copy made of some colors. a picture only has some hundred translucent ones, and powf is slow
    struct { u32 In, Out; } Known[1024];
};

struct ScreenBuffer
{
    ScreenStrip* Strips; // ScreenStripCount, the same for all buffers
    int          Index;
};

// takes the memory for the buffers, so that opening can't fail for that later
Result Screen_Init();
// the buffers start out transparent
Result Screen_Open();
// needs the same programs as Screen_Show, they can be seen until it's done
void   Screen_Close(u64 behind_pid, u64 console_pid);

// the next one to draw. false while the display still reads it
bool   Screen_GetBuffer(ScreenBuffer* out);
// copies pixels of the strip that y0 is in to the buffer. x has to be a multiple of 16, y of 8
void   Screen_Copy(ScreenStrip& strip, int x0, int y0, int x1, int y1);
Result Screen_Present();

// for the program behind it, until the layer closes. the console decides if the screen changes
void   Screen_Ask120Hz(bool ask);

// call it again when one of the programs behind the layer changes. console_pid draws the volume, notifications and so on
Result Screen_Show(u64 behind_pid, u64 console_pid);
// the last picture can stay on screen, but it isn't in screenshots. the display only takes one more until it's shown again
void   Screen_Hide();

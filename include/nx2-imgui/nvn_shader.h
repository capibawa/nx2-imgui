// loads shaders for nvn that uam2 compiled on a pc, as games have no shader compiler. it only needs this file, so any mod with
// nvn calls of its own can use it. see docs/game-mods.md, and examples/mod/vignette
//
//   NvnShaderControl control;
//   if (const char* error = LoadNvnShader(&control, memory, glow_fsh_dksh)) ...
//
// then give nvnProgramSetShaders the gpu address of the memory, and &control
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// describes a shader for the gpu of the switch 2, in the oldest version, which every game's nvn takes.
// what isn't used here is 0
struct alignas(8) NvnShaderControl
{
    uint32_t Magic = 0x98761234;
    uint32_t CodeVersion = 201, Version = 0;
    uint16_t Architecture = 0x170, Implementation = 0xE;
    uint32_t Unused10[8];
    uint32_t Size = 0xD0, Unused34;
    // in bytes from the shader's start, which is its header
    uint32_t CodeEnd, ConstantsSize, ConstantsStart, TotalSize, Entry;
    uint32_t RegisterCount, ScratchSize;
    uint8_t  Unused54[2], Stage, Unused57[3], IsPerSample, Unused5B[7], ColorTargets, Unused63[0x35];
    uint32_t End98 = 0xD0; // of the control, where optional parts would start
    uint8_t  Unused9C[11], HasNewFeedback = 1, UnusedA8[0x14];
    uint32_t EndBC = 0xD0, UnusedC0, EndC4 = 0xD0, EndC8 = 0xD0, UnusedCC;
    uint8_t  Newer[8]; // of later versions. nvn wants one of them to be 0 for this one too
};
static_assert(sizeof(NvnShaderControl) == 0xD8 && offsetof(NvnShaderControl, CodeEnd) == 0x38 && offsetof(NvnShaderControl, Stage) == 0x56 &&
              offsetof(NvnShaderControl, IsPerSample) == 0x5A && offsetof(NvnShaderControl, ColorTargets) == 0x62 &&
              offsetof(NvnShaderControl, End98) == 0x98 && offsetof(NvnShaderControl, HasNewFeedback) == 0xA7 && offsetof(NvnShaderControl, EndC8) == 0xC8);

// dksh is a vertex or fragment shader from uam2. returns why it can't be used, or null.
// memory has to be a multiple of 0x100 and have space for sizeof(dksh), in a pool with the flag for shader code. the last 0x800 bytes
// of a pool can't be used. if ScratchSize isn't 0 after this, the shader also needs nvnCommandBufferSetShaderScratchMemory
inline const char* LoadNvnShader(NvnShaderControl* out, void* memory, const unsigned char* dksh)
{
    // nvn takes the same code as drako3d, but another description of it
    struct { uint32_t Magic, HeaderSize, CodeAt, CodeSize, ProgramAt, ProgramCount; } header;
    struct
    {
        uint32_t Stage, Entry, RegisterCount, ConstantsAt, ConstantsSize, ScratchSize;
        uint8_t  HasTable, HasEarlyTests, HasPostDepthCoverage, IsPerSample; // these are only for fragment shaders
        uint32_t Table[4], Unused;
        uint16_t WritesDepth;
    } program;
    memcpy(&header, dksh, sizeof(header));
    if (header.Magic != 0x48534B44)
        return "this isn't a .dksh file";
    memcpy(&program, dksh + header.ProgramAt, sizeof(program));
    if (program.Entry != 0)
        return "this shader is for switch 1, compile it with uam2";
    if (program.Stage > 1)
        return "only vertex and fragment shaders can be loaded";
    const bool is_fragment = program.Stage == 1;
    // it isn't known where nvn wants these
    if (is_fragment && (program.HasEarlyTests || program.HasPostDepthCoverage || program.WritesDepth != 0))
        return "shaders with gl_FragDepth, early_fragment_tests or post_depth_coverage can't be loaded";

    memcpy(memory, dksh + header.CodeAt, header.CodeSize);
    *out = {};
    const bool has_constants = program.ConstantsSize != 0;
    out->CodeEnd = out->ConstantsStart = has_constants ? program.ConstantsAt : header.CodeSize;
    out->ConstantsSize = program.ConstantsSize;
    out->TotalSize = header.CodeSize;
    out->RegisterCount = program.RegisterCount;
    out->ScratchSize = program.ScratchSize;
    out->Stage = (uint8_t)program.Stage;
    if (is_fragment)
    {
        out->IsPerSample = program.IsPerSample;
        // the shader's header has four bits for each target, one for each color
        uint32_t targets;
        memcpy(&targets, dksh + header.CodeAt + 0x48, sizeof(targets));
        for (; targets != 0; targets >>= 4)
            out->ColorTargets += (targets & 0xF) != 0;
    }
    return nullptr;
}

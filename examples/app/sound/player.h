// plays a sound with the console's audio renderer, which does the mixing and changes the sample rate.
// copy it into your app together with wav.h, it only needs libounce
#pragma once
#include "wav.h"
#include <switch.h>
#include <algorithm>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

struct SoundPlayer
{
    float              Volume = 0.5f; // up to 1

    static constexpr int Voice = 0;   // there can be more, for sounds at the same time
    AudioDriver        Driver;
    AudioDriverWaveBuf Buffer = {};
    void*              Memory = nullptr;
    int                Pool = 0;
    int                Length = 0;    // positions count the samples of one channel

    Result Create()
    {
        static constexpr AudioRendererConfig config =
        {
            .output_rate = AudioRendererOutputRate_48kHz,
            .num_voices = 2, // also the number of channels in all of them. a sound in stereo has two
            .num_effects = 0,
            .num_sinks = 1,
            .num_mix_objs = 1,
            .num_mix_buffers = 2,
        };
        Result rc = audrenInitialize(&config);
        if (R_SUCCEEDED(rc))
            rc = audrvCreate(&Driver, &config, 2);
        if (R_FAILED(rc))
            return rc;
        static constexpr u8 channels[] = { 0, 1 };
        audrvDeviceSinkAdd(&Driver, AUDREN_DEFAULT_DEVICE_NAME, 2, channels);
        rc = audrvUpdate(&Driver);
        if (R_SUCCEEDED(rc))
            rc = audrenStartAudioRenderer();
        return rc;
    }

    void Destroy()
    {
        audrenExit(); // nothing reads the memory after this
        audrvClose(&Driver);
        free(Memory);
    }

    // call it every frame. the renderer only knows about changes after this
    Result Update()
    {
        audrvVoiceSetVolume(&Driver, Voice, Volume * Volume); // half of it sounds louder than half as loud
        return audrvUpdate(&Driver);
    }

    // stops the last sound. the new one starts with Play(). it can be empty
    Result SetSound(const Sound& sound)
    {
        const Result rc = RemoveSound();
        if (R_FAILED(rc) || sound.Samples.empty())
            return rc;

        // the renderer reads it by itself, from whole pages that it was told about
        const size_t size = sound.Samples.size() * sizeof(s16);
        const size_t memory_size = (size + AUDREN_MEMPOOL_ALIGNMENT - 1) & ~(size_t)(AUDREN_MEMPOOL_ALIGNMENT - 1);
        Memory = memalign(AUDREN_MEMPOOL_ALIGNMENT, memory_size);
        if (Memory == nullptr)
            return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
        memcpy(Memory, sound.Samples.data(), size);
        armDCacheFlush(Memory, memory_size);
        Pool = audrvMemPoolAdd(&Driver, Memory, memory_size);
        audrvMemPoolAttach(&Driver, Pool);

        audrvVoiceInit(&Driver, Voice, sound.Channels, PcmFormat_Int16, sound.Rate);
        audrvVoiceSetDestinationMix(&Driver, Voice, AUDREN_FINAL_MIX_ID);
        for (int side = 0; side < 2; side++) // mono goes to both
            audrvVoiceSetMixFactor(&Driver, Voice, 1, std::min(side, sound.Channels - 1), side);

        Length = sound.Samples.size() / sound.Channels;
        Buffer = {};
        Buffer.data_raw = Memory;
        Buffer.size = size;
        Buffer.end_sample_offset = Length;
        Seek(0);
        return 0;
    }

    Result RemoveSound()
    {
        if (Memory == nullptr)
            return 0;
        audrvVoiceDrop(&Driver, Voice);
        Result rc = audrvUpdate(&Driver);
        audrenWaitFrame();
        // the renderer can read the memory until it says that it let go of it
        audrvMemPoolDetach(&Driver, Pool);
        while (R_SUCCEEDED(rc) && Driver.in_mempools[Pool].state != AudioRendererMemPoolState_Detached)
        {
            rc = audrvUpdate(&Driver);
            audrenWaitFrame();
        }
        if (R_FAILED(rc))
            return rc;
        audrvMemPoolRemove(&Driver, Pool);
        free(Memory);
        Memory = nullptr;
        Buffer = {};
        Length = 0;
        return 0;
    }

    bool IsPlaying() { return audrvVoiceIsPlaying(&Driver, Voice); }
    bool IsOver() const { return Buffer.state == AudioDriverWaveBufState_Done; }

    // starts again after the end
    void Play()
    {
        if (Length == 0)
            return;
        if (IsOver())
            Seek(0);
        audrvVoiceStart(&Driver, Voice);
    }

    void Pause() { audrvVoiceSetPaused(&Driver, Voice, true); }

    int GetPosition()
    {
        if (IsOver())
            return Length;
        return std::min<int>(Buffer.start_sample_offset + audrvVoiceGetPlayedSampleCount(&Driver, Voice), Length);
    }

    void Seek(int position)
    {
        if (Length == 0)
            return;
        const bool is_playing = IsPlaying();
        audrvVoiceStop(&Driver, Voice);
        Buffer.start_sample_offset = std::min(position, Length - 1);
        audrvVoiceAddWaveBuf(&Driver, Voice, &Buffer);
        audrvVoiceSetPaused(&Driver, Voice, !is_playing);
    }
};

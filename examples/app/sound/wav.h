// reads wav files. copy it into your app, it only needs the standard library
#pragma once
#include <algorithm>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <string>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

struct Sound
{
    int                  Rate = 0;     // of samples per second, for each channel
    int                  Channels = 0;
    std::vector<int16_t> Samples;      // left and right take turns in stereo
};

template<typename T> static inline T ReadNumber(const char* data)
{
    T value;
    memcpy(&value, data, sizeof(value));
    return value;
}

// what the file has can be 8, 16, 24 or 32 bits, or float. returns what is wrong with it, or nothing
static inline std::string ReadWav(const std::string& file, Sound* out)
{
    if (file.size() < 12 || file.compare(0, 4, "RIFF") != 0 || file.compare(8, 4, "WAVE") != 0)
        return "This isn't a WAV file";

    // a list of parts, each with a name and size. "fmt " comes before "data", and others can be anywhere
    int format = 0, bits = 0;
    for (size_t start = 12; start + 8 <= file.size();)
    {
        const char* part = &file[start + 8];
        const size_t rest = file.size() - start - 8;
        const size_t part_size = ReadNumber<uint32_t>(&file[start + 4]);
        const size_t size = std::min(part_size, rest); // files can be cut off, or written before their size was known
        if (file.compare(start, 4, "fmt ") == 0 && size >= 16)
        {
            format = ReadNumber<uint16_t>(part);
            out->Channels = ReadNumber<uint16_t>(part + 2);
            out->Rate = ReadNumber<uint32_t>(part + 4);
            bits = ReadNumber<uint16_t>(part + 14);
            if (format == 0xFFFE && size >= 26) // the real one is further back
                format = ReadNumber<uint16_t>(part + 24);
        }
        else if (file.compare(start, 4, "data") == 0)
        {
            const bool is_float = format == 3 && bits == 32;
            if (!is_float && (format != 1 || (bits != 8 && bits != 16 && bits != 24 && bits != 32)))
                return "Only WAV files with PCM or float samples are supported";
            if (out->Channels != 1 && out->Channels != 2)
                return "Only mono and stereo files are supported. This one has " + std::to_string(out->Channels) + " channels";
            const size_t sample_size = bits / 8, count = size / sample_size / out->Channels * out->Channels;
            if (count == 0 || out->Rate <= 0)
                return "This WAV file has no sound";
            out->Samples.resize(count);
            for (size_t i = 0; i < count; i++)
            {
                const char* sample = part + i * sample_size;
                if (is_float)
                    out->Samples[i] = fmaxf(-1, fminf(1, ReadNumber<float>(sample))) * INT16_MAX;
                else if (bits == 8)
                    out->Samples[i] = ((uint8_t)*sample - 128) * 256;
                else
                    out->Samples[i] = ReadNumber<int16_t>(sample + sample_size - 2); // the upper 16 bits
            }
            return "";
        }
        start += 8 + part_size + part_size % 2;
    }
    return "This WAV file has no sound";
}

// the same for a path
static inline std::string LoadWav(const char* path, Sound* out)
{
    static constexpr off_t max_size = 64000000; // the app stands still while it reads
    const int handle = open(path, O_RDONLY); // not with fopen, which reads 1 KB at a time from the card
    struct stat info;
    std::string file;
    ssize_t size = -1;
    if (handle >= 0 && fstat(handle, &info) == 0)
    {
        if (info.st_size > max_size)
        {
            close(handle);
            return "This file is larger than 64 MB";
        }
        file.resize(info.st_size);
        size = read(handle, file.data(), file.size());
    }
    const int error = errno;
    if (handle >= 0)
        close(handle);
    if (size < 0)
        return std::string("Can't read this file: ") + strerror(error);
    file.resize(size);
    return ReadWav(file, out);
}

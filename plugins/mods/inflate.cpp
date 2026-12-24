#include "inflate.h"
#include <string.h>

static constexpr int MaxLength = 15; // of a code, in bits

struct Reader
{
    const u8* Data;
    size_t    Size, Bit;
    bool      IsBroken;

    int Read(int count)
    {
        int value = 0;
        for (int i = 0; i < count; i++, Bit++)
        {
            if (Bit / 8 >= Size)
            {
                IsBroken = true;
                return 0;
            }
            value |= (Data[Bit / 8] >> (Bit % 8) & 1) << i;
        }
        return value;
    }
};

// codes of the same length follow each other, so that their counts are enough
struct Codes
{
    u16 Counts[MaxLength + 1], Symbols[288];

    void Make(const u8* lengths, int count)
    {
        memset(Counts, 0, sizeof(Counts));
        for (int i = 0; i < count; i++)
            Counts[lengths[i]]++;
        Counts[0] = 0;
        int next = 0;
        for (int length = 1; length <= MaxLength; length++)
            for (int i = 0; i < count; i++)
                if (lengths[i] == length)
                    Symbols[next++] = i;
    }

    int Read(Reader& in) const
    {
        int code = 0, first = 0, index = 0;
        for (int length = 1; length <= MaxLength; length++)
        {
            code |= in.Read(1);
            if (code - first < Counts[length])
                return Symbols[index + code - first];
            index += Counts[length];
            first = (first + Counts[length]) << 1;
            code <<= 1;
        }
        in.IsBroken = true;
        return 0;
    }
};

static void ReadCodes(Reader& in, bool is_fixed, Codes& literals, Codes& distances)
{
    u8 lengths[288 + 32] = {};
    if (is_fixed)
    {
        for (int i = 0; i < 288; i++)
            lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        literals.Make(lengths, 288);
        memset(lengths, 5, 30);
        distances.Make(lengths, 30);
        return;
    }
    static constexpr u8 order[] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    const int literal_count = in.Read(5) + 257, distance_count = in.Read(5) + 1, length_count = in.Read(4) + 4;
    for (int i = 0; i < length_count; i++)
        lengths[order[i]] = in.Read(3);
    Codes codes;
    codes.Make(lengths, 19);
    memset(lengths, 0, sizeof(lengths));
    if (literal_count > 286)
        in.IsBroken = true;
    for (int i = 0; i < literal_count + distance_count && !in.IsBroken;)
    {
        const int symbol = codes.Read(in);
        if (symbol < 16)
        {
            lengths[i++] = symbol;
            continue;
        }
        const u8 repeated = symbol == 16 && i > 0 ? lengths[i - 1] : 0;
        int count = symbol == 16 ? 3 + in.Read(2) : symbol == 17 ? 3 + in.Read(3) : 11 + in.Read(7);
        if (i + count > literal_count + distance_count)
            in.IsBroken = true;
        while (count-- > 0 && !in.IsBroken)
            lengths[i++] = repeated;
    }
    literals.Make(lengths, literal_count);
    distances.Make(lengths + literal_count, distance_count);
}

// both start small, and then every few symbols stand for twice as many values
static int ReadValue(Reader& in, int symbol, int first, int per_step)
{
    if (symbol < 2 * per_step)
        return first + symbol;
    const int extra = symbol / per_step - 1;
    return first + ((per_step + symbol % per_step) << extra) + in.Read(extra);
}

size_t Inflate(const u8* data, size_t size, u8* out, size_t capacity)
{
    Reader in = { data, size };
    size_t written = 0;
    bool is_last = false;
    while (!is_last && !in.IsBroken)
    {
        is_last = in.Read(1);
        const int type = in.Read(2);
        if (type == 3)
            return 0;
        if (type == 0)
        {
            in.Bit = (in.Bit + 7) & ~7ul;
            const int count = in.Read(16);
            if (in.Read(16) != (count ^ 0xFFFF) || written + count > capacity)
                return 0;
            for (int i = 0; i < count; i++)
                out[written++] = in.Read(8);
            continue;
        }
        Codes literals, distances;
        ReadCodes(in, type == 1, literals, distances);
        while (!in.IsBroken)
        {
            const int symbol = literals.Read(in);
            if (symbol == 256)
                break;
            if (symbol < 256)
            {
                if (written == capacity)
                    return 0;
                out[written++] = symbol;
                continue;
            }
            if (symbol > 285)
                return 0;
            const size_t length = symbol == 285 ? 258 : ReadValue(in, symbol - 257, 3, 4);
            const int distance_symbol = distances.Read(in);
            if (distance_symbol > 29)
                return 0;
            const size_t distance = ReadValue(in, distance_symbol, 1, 2);
            if (distance > written || length > capacity - written)
                return 0;
            for (size_t i = 0; i < length; i++, written++)
                out[written] = out[written - distance];
        }
    }
    return in.IsBroken ? 0 : written;
}

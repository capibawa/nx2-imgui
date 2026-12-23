// addresses in ascending order, and their values. small, because games plan with all of their memory
#pragma once
#include <switch.h>
#include <string.h>

struct Matches
{
    u32  Count;
    u32  Size; // of the data
    u32  TypeSize;
    bool HasValues; // or all have the same one
    u32  Value;
    u8   Data[0x20000];

    void Reset(u32 type_size, bool has_values, u32 value)
    {
        Count = Size = 0;
        TypeSize = type_size;
        HasValues = has_values;
        Value = value;
    }
};

// each address is the distance from the last one, 7 bits per byte
struct MatchWriter
{
    static constexpr u32 MaxSize = 10 + sizeof(u32);

    Matches& List;
    u64      Last = 0;
    bool     Full = false;

    void Add(u64 address, u32 value)
    {
        Full |= List.Size + MaxSize > sizeof(List.Data);
        if (Full)
            return;
        u64 distance = (address - Last) / List.TypeSize;
        Last = address;
        for (; distance >= 0x80; distance >>= 7)
            List.Data[List.Size++] = 0x80 | (distance & 0x7F);
        List.Data[List.Size++] = distance;
        if (List.HasValues)
        {
            memcpy(&List.Data[List.Size], &value, List.TypeSize);
            List.Size += List.TypeSize;
        }
        List.Count++;
    }
};

struct MatchReader
{
    const Matches& List;
    u64            Address = 0;
    u32            Value = 0;
    u32            Position = 0;

    bool Next()
    {
        if (Position == List.Size)
            return false;
        u64 distance = 0;
        int shift = 0;
        u8 byte;
        do
        {
            byte = List.Data[Position++];
            distance |= (u64)(byte & 0x7F) << shift;
            shift += 7;
        } while ((byte & 0x80) != 0);
        Address += distance * List.TypeSize;
        Value = List.Value;
        if (List.HasValues)
        {
            Value = 0;
            memcpy(&Value, &List.Data[Position], List.TypeSize);
            Position += List.TypeSize;
        }
        return true;
    }
};

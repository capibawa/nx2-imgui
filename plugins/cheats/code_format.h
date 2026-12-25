// how atmosphère's cheat codes are encoded, for the plugin and the helper. from its docs/features/cheats.md
#pragma once
#include <switch.h>

// 0 is the first digit
static constexpr u32 GetDigit(u32 word, int index) { return word >> (28 - 4 * index) & 0xF; }
static constexpr bool IsWidth(u32 size) { return size == 1 || size == 2 || size == 4 || size == 8; }

// starts an if. what's in it goes on until an end or else
static constexpr bool IsCondition(u32 word)
{
    const u32 type = GetDigit(word, 0);
    return type == 1 || type == 8 || word >> 24 == 0xC0 || word >> 24 == 0xC4;
}

// in words, from the first one of a code. 0 if there is no such code
static constexpr u32 GetCodeLength(u32 word)
{
    const u32 size = GetDigit(word, 1), value_length = size == 8 ? 2 : 1;
    const auto is_region = [=](int index) { return GetDigit(word, index) <= 4; };
    switch (GetDigit(word, 0))
    {
    case 0x0: return IsWidth(size) && is_region(2) ? 2 + value_length : 0;
    case 0x1: return IsWidth(size) && is_region(2) && GetDigit(word, 3) - 1 < 6 && GetDigit(word, 4) <= 1 ? 2 + value_length : 0;
    case 0x2: return size <= 1 ? 1 : 0;
    case 0x3: return size == 0 ? 2 : size == 1 ? 1 : 0;
    case 0x4: return 3;
    case 0x5: return IsWidth(size) && is_region(2) && GetDigit(word, 4) <= 3 ? 2 : 0;
    case 0x6: return IsWidth(size) ? 3 : 0;
    case 0x7: return IsWidth(size) && GetDigit(word, 4) <= 4 ? 2 : 0;
    case 0x8: return 1;
    case 0x9:
    {
        const u32 operation = GetDigit(word, 2);
        if (!IsWidth(size) || operation > 13 || (operation >= 10 && size < 4))
            return 0;
        return GetDigit(word, 5) == 0 ? 1 : 1 + value_length;
    }
    case 0xA:
    {
        const u32 offset = GetDigit(word, 5);
        if (!IsWidth(size) || offset > 5 || (offset >= 3 && !is_region(6)))
            return 0;
        return offset == 2 || offset >= 4 ? 2 : 1;
    }
    case 0xC: break;
    case 0xF:
        if (word >> 20 == 0xFFF)
            return GetDigit(word, 5) == 0 || GetDigit(word, 5) == 2 ? 2 : 1;
        return word >> 20 == 0xFF0 || word >> 20 == 0xFF1 ? 1 : 0;
    default:  return 0;
    }
    switch (size)
    {
    case 0x0:
    {
        const u32 width = GetDigit(word, 2), operand = GetDigit(word, 5);
        if (!IsWidth(width) || GetDigit(word, 3) - 1 >= 6 || operand > 5 || (operand <= 1 && !is_region(6)))
            return 0;
        return operand == 4 ? (width == 8 ? 3 : 2) : operand == 0 || operand == 2 ? 2 : 1;
    }
    case 0x1: return GetDigit(word, 6) <= 3 ? 1 : 0;
    case 0x2: return GetDigit(word, 2) <= 3 ? 1 : 0;
    case 0x3: return 1;
    case 0x4: return 3;
    default:  return 0;
    }
}

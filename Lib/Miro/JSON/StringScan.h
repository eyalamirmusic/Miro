#pragma once

#include <ESIMD/ByteClass.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

// gcc 14 and up vectorises the plain loop, inline, and beats an ESIMD call.
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 14
#define MIRO_PLAIN_SCAN_IS_VECTORISED 1
#else
#define MIRO_PLAIN_SCAN_IS_VECTORISED 0
#endif

#if defined(_MSC_VER)
#define MIRO_NOINLINE __declspec(noinline)
#else
#define MIRO_NOINLINE __attribute__((noinline))
#endif

// Internal to the JSON parser and printer: no public header may include this,
// so that ESIMD stays a private dependency.
namespace Miro::Json::Detail
{

// With fewer bytes than this to look at, ESIMD isn't worth its call.
constexpr auto longScanSize = std::ptrdiff_t {128};

// Eight bytes at once. Each has...() is true when any of the bytes matches.
struct ByteWord
{
    static constexpr std::uint64_t repeat(std::uint8_t byte)
    {
        return 0x0101010101010101u * byte;
    }

    // limit can be up to 0x80.
    constexpr bool hasBelow(std::uint8_t limit) const
    {
        return ((bytes - repeat(limit)) & ~bytes & repeat(0x80)) != 0;
    }

    constexpr bool has(char c) const
    {
        auto matchesAreZero = bytes ^ repeat(static_cast<std::uint8_t>(c));
        return ByteWord {matchesAreZero}.hasBelow(1);
    }

    std::uint64_t bytes = 0;
};

// The first byte in [begin, end) that is in breaks, or end, through ESIMD.
const char* findBreakWithSimd(const char* begin,
                              const char* end,
                              const esimd::ByteClass& breaks);

template <typename Breaks>
inline const char* findBreak(const char* begin, const char* end, Breaks breaks)
{
    while (begin != end && !breaks.contains(*begin))
        ++begin;

    return begin;
}

// The same, kept one byte at a time. gcc vectorises findBreak(), and the setup
// for that costs a very short string more than it saves.
template <typename Breaks>
inline const char*
    findBreakByteByByte(const char* begin, const char* end, Breaks breaks)
{
#if MIRO_PLAIN_SCAN_IS_VECTORISED
#pragma GCC novector
#endif
    while (begin != end && !breaks.contains(*begin))
        ++begin;

    return begin;
}

// The same, eight bytes at a time.
template <typename Breaks>
inline const char*
    findBreakByWords(const char* begin, const char* end, Breaks breaks)
{
    constexpr auto wordSize = std::ptrdiff_t {sizeof(ByteWord)};

    while (end - begin >= wordSize)
    {
        auto word = ByteWord {};
        std::memcpy(&word.bytes, begin, sizeof(word.bytes));

        if (breaks.anyIn(word))
            break;

        begin += wordSize;
    }

    return findBreakByteByByte(begin, end, breaks);
}

// findStringBreak() after its first bytes, of which at least 112 are left. Out of
// line, to keep the code that every short string runs through small.
//
// An ESIMD call costs 5 to 10 ns however soon it finds a break, and the parser
// can't see a string's length up front. Going by words this far first saves
// enough to pay for the call: with 48 bytes here, MSVC took 8% longer than byte
// by byte to parse a 64 byte string (a SHA-256 in hex), on a Ryzen 9800X3D.
template <typename Breaks>
MIRO_NOINLINE const char*
    findLateStringBreak(const char* begin, const char* end, Breaks breaks)
{
    constexpr auto wordsSize = std::ptrdiff_t {80};
    constexpr auto simdStep = std::ptrdiff_t {32};

    auto* wordsEnd = begin + wordsSize;
    auto* found = findBreakByWords(begin, wordsEnd, breaks);

    if (found != wordsEnd)
        return found;

    // ESIMD would take what is left after its last full step byte by byte.
    auto* simdEnd = end - (end - wordsEnd) % simdStep;
    found = findBreakWithSimd(wordsEnd, simdEnd, Breaks::byteClass);

    if (found != simdEnd)
        return found;

    return findBreakByWords(simdEnd, end, breaks);
}

// The first byte in [begin, end) that is in breaks, or end, for when the break
// can come long before end. Breaks describes one set of bytes in three ways:
// contains(char), anyIn(ByteWord) and byteClass.
template <typename Breaks>
inline const char* findStringBreak(const char* begin, const char* end, Breaks breaks)
{
    constexpr auto byteByByteSize = std::ptrdiff_t {16};

    if (end - begin < longScanSize)
        return findBreak(begin, end, breaks);

    auto* byteByByteEnd = begin + byteByByteSize;
    auto* found = findBreakByteByByte(begin, byteByByteEnd, breaks);

    if (found != byteByByteEnd)
        return found;

    if constexpr (MIRO_PLAIN_SCAN_IS_VECTORISED)
        return findBreak(byteByByteEnd, end, breaks);
    else
        return findLateStringBreak(byteByByteEnd, end, breaks);
}

// The same without a call to ESIMD, for when end is near.
template <typename Breaks>
inline const char*
    findNearStringBreak(const char* begin, const char* end, Breaks breaks)
{
    if constexpr (MIRO_PLAIN_SCAN_IS_VECTORISED)
        return findBreak(begin, end, breaks);
    else
        return findBreakByWords(begin, end, breaks);
}

// Whether findNearStringBreak() is the one to use on a string of this size.
constexpr bool isNearScanFaster(std::size_t size)
{
    return MIRO_PLAIN_SCAN_IS_VECTORISED
           || size < static_cast<std::size_t>(longScanSize);
}

} // namespace Miro::Json::Detail

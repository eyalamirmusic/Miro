#include "StringScan.h"

#include <ESIMD/ESIMD.h>

#include <algorithm>
#include <cstdint>

namespace Miro::Json::Detail
{

const char* findBreakWithSimd(const char* begin,
                              const char* end,
                              const esimd::ByteClass& breaks)
{
    // ESIMD counts in int, so a longer range goes through in chunks.
    constexpr auto maxChunk = std::ptrdiff_t {1} << 30;

    while (begin != end)
    {
        auto count =
            static_cast<int>(std::min<std::ptrdiff_t>(end - begin, maxChunk));
        auto* bytes = reinterpret_cast<const std::uint8_t*>(begin);
        auto index = esimd::findFirst(bytes, count, breaks);

        begin += index;

        if (index != count)
            break;
    }

    return begin;
}

} // namespace Miro::Json::Detail

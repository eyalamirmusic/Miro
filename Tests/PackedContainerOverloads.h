#pragma once

#include <Miro/Reflect.h>

#include <array>
#include <cstddef>
#include <vector>

// What a format's header declares so that plain std::vector and std::array
// fields of numbers are offered to its reflector in one call. Without these
// two overloads Miro walks them.
namespace Miro
{

template <Packable T>
void reflectValue(Reflector& ref, std::vector<T>& value)
{
    reflectPacked(ref, value);
}

template <Packable T, std::size_t N>
void reflectValue(Reflector& ref, std::array<T, N>& value)
{
    reflectPacked(ref, value);
}

} // namespace Miro

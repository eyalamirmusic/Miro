#pragma once

#include "ReflectContainers.h"

#include <array>
#include <concepts>
#include <cstddef>
#include <span>
#include <vector>

// Miro reflects a std::vector or std::array one element at a time, and
// that does not change here. reflectPacked() reflects the same containers
// the same way, except that a container of fixed-width numbers is first
// offered to the reflector whole (tryVisit with a PackedArrayRef), and the
// walk only happens when it declines. Any other element type is walked as usual.
//
// Nothing in Miro calls reflectPacked(). A format that wants plain
// std::vector fields to reach its hook declares, in namespace Miro,
//
//   template <Packable T>
//   void reflectValue(Reflector& ref, std::vector<T>& value)
//   {
//       reflectPacked(ref, value);
//   }
//
// in a header that every source file reflecting those types includes. A
// file that misses it gets Miro's walk for the whole program.

namespace Miro
{

// A fixed-width number that PackedArrayRef can hold.
template <typename T>
concept Packable = std::constructible_from<PackedArrayRef::Variant, std::span<T>>;

namespace Detail
{

template <typename T>
void reflectElementsOfferedWhole(Reflector& ref,
                                 std::span<T> elements,
                                 const Options& childOpts)
{
    if constexpr (Packable<T>)
    {
        auto block = BlockRef {PackedArrayRef {elements}};

        if (ref.tryVisit(block) == VisitResult::handled)
            return;
    }

    for (std::size_t i = 0; i < elements.size(); ++i)
        reflectValue(ref.atIndex(i, childOpts), elements[i]);
}

template <typename T>
void reflectPackedVector(Reflector& ref, std::vector<T>& value)
{
    auto childOpts = childOptionsFor<T>(ref.options());

    if (ref.isSaving())
    {
        if (ref.isSchema())
        {
            auto inner = T {};
            reflectValue(ref.atIndex(0, childOpts), inner);
        }
        else
        {
            ref.resizeArray(value.size());
            reflectElementsOfferedWhole(ref, std::span<T> {value}, childOpts);
        }
    }
    else
    {
        value.resize(ref.arraySize());
        reflectElementsOfferedWhole(ref, std::span<T> {value}, childOpts);
    }
}

template <typename T, std::size_t N>
void reflectPackedArray(Reflector& ref, std::array<T, N>& value)
{
    auto childOpts = childOptionsFor<T>(ref.options());

    if (ref.isSaving())
    {
        if (ref.isSchema())
        {
            ref.setArrayBounds(N, N);
            auto inner = T {};
            reflectValue(ref.atIndex(0, childOpts), inner);
        }
        else
        {
            ref.resizeArray(N);
            reflectElementsOfferedWhole(ref, std::span<T> {value}, childOpts);
        }
    }
    else
    {
        auto size = ref.arraySize();
        auto count = size < N ? size : N;
        auto loaded = std::span<T> {value.data(), count};
        reflectElementsOfferedWhole(ref, loaded, childOpts);
    }
}

} // namespace Detail

template <typename T>
void reflectPacked(Reflector& ref, std::vector<T>& value)
{
    Detail::reflectPackedVector(ref, value);
}

template <typename T, std::size_t N>
void reflectPacked(Reflector& ref, std::array<T, N>& value)
{
    Detail::reflectPackedArray(ref, value);
}

} // namespace Miro

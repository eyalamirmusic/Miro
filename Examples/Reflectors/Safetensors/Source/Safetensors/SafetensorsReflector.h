#pragma once

#include "Safetensors.h"

#include <Miro/Reflect.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Saves a plain reflected struct as a safetensors file and loads it back,
// the way a PyTorch checkpoint names a model's parameters: each tensor's
// name is the dotted path to its field.
//
//   struct Linear    { std::vector<float> weight, bias;   MIRO_REFLECT(weight, bias) };
//   struct Attention { Linear query, key, value;          MIRO_REFLECT(query, key, value) };
//   struct Encoder   { std::vector<Attention> layer;      MIRO_REFLECT(layer) };
//
//   auto encoder = Encoder {};
//   Safetensors::loadFromTensorFile("model.safetensors", encoder);
//
// reads "layer.0.query.weight", "layer.0.query.bias" and so on, each with
// one read straight into the vector, for as many layers as the file has.
//
// A std::vector of numbers is one tensor and loads any shape, flattened
// row-major; it saves as [n]. A single number is a tensor of shape []. A
// struct member appends ".member" to the path, and an element of any other
// vector appends ".index", so a std::vector<Vec3> with struct Vec3 { float
// x, y, z; } is three [] tensors per element, "positions.0.x" and so on.
// MIRO_REFLECT_MEMBERS names members whose key is not a C++ identifier,
// such as "LayerNorm" or "0".
//
// Anything else throws a FormatError naming the tensor: a string, a bool,
// a dtype or shape in the file that differs from the C++ value, a tensor
// the file does not have, or one tensor (such as an [n, 3] "positions")
// loaded into a vector of structs. Tensors in the file that the value does
// not name are ignored.

namespace Miro
{

// Hands every std::vector of numbers to the reflector in one call. Every
// source file that reflects a type saved to safetensors must include this
// header, or Miro walks those vectors.
template <Packable T>
void reflectValue(Reflector& ref, std::vector<T>& value)
{
    reflectPacked(ref, value);
}

} // namespace Miro

namespace Safetensors
{

// `declined` makes the loader decline every block offered through
// tryVisit, so Miro visits every number on its own. It exists to measure the difference.
enum class PackedHooks
{
    taken,
    declined
};

struct TransferReport
{
    // One per tensor read or written in a single call.
    std::size_t bulkTransferCount = 0;

    // One per element Miro visited on its own.
    std::size_t elementVisitCount = 0;

    // Tensor bytes read from or written to the file.
    std::uint64_t transferredByteCount = 0;
};

namespace Detail
{

using ReflectRoot = std::function<void(Miro::Reflector&)>;

TransferReport saveReflected(const std::string& path,
                             Miro::Options rootOptions,
                             const ReflectRoot& reflectRoot);

TransferReport loadReflected(const std::string& path,
                             Miro::Options rootOptions,
                             PackedHooks packedHooks,
                             const ReflectRoot& reflectRoot);

} // namespace Detail

template <typename T>
TransferReport saveToTensorFile(const std::string& path, const T& value)
{
    return Detail::saveReflected(path,
                                 Miro::Detail::topLevelOptions<T>(Miro::Mode::Save),
                                 [&value](Miro::Reflector& ref)
                                 {
                                     using Miro::Detail::reflectValue;
                                     reflectValue(ref, const_cast<T&>(value));
                                 });
}

template <typename T>
TransferReport loadFromTensorFile(const std::string& path,
                                  T& value,
                                  PackedHooks packedHooks = PackedHooks::taken)
{
    return Detail::loadReflected(path,
                                 Miro::Detail::topLevelOptions<T>(Miro::Mode::Load),
                                 packedHooks,
                                 [&value](Miro::Reflector& ref)
                                 {
                                     using Miro::Detail::reflectValue;
                                     reflectValue(ref, value);
                                 });
}

} // namespace Safetensors

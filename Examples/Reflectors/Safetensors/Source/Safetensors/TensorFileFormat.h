#pragma once

#include "Safetensors.h"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The parts of the format both the dynamic API and the reflector use:
// reading and validating the header, reading one tensor's bytes, and
// writing a file. Not included by users.

namespace Safetensors::Detail
{

std::optional<DataType> findDataTypeByName(std::string_view name);

// Throws a FormatError when the byte count does not fit in 64 bits.
std::uint64_t calculateTensorByteCount(DataType dataType,
                                       std::span<const std::uint64_t> shape);

struct TensorLocation
{
    DataType dataType = DataType::Float32;
    std::vector<std::uint64_t> shape;

    // Relative to the start of the byte buffer; `end` is one past the last byte.
    std::uint64_t begin = 0;
    std::uint64_t end = 0;
};

struct TensorFileHeader
{
    std::map<std::string, TensorLocation, std::less<>> tensors;
    std::map<std::string, std::string> metadata;
};

// Opens a file and validates its header against the file's size on
// construction, so every later read stays inside the file.
class TensorFileReader
{
public:
    explicit TensorFileReader(const std::string& path);

    const TensorFileHeader& getHeader() const;

    // One seek and one read. `destination` must be exactly the tensor's size.
    void readTensorBytes(std::string_view name,
                         const TensorLocation& location,
                         std::span<std::byte> destination);

private:
    std::ifstream stream;
    std::uint64_t byteBufferStart = 0;
    TensorFileHeader header;
};

struct TensorToWrite
{
    std::string_view name;
    DataType dataType = DataType::Float32;
    std::span<const std::uint64_t> shape;
    std::span<const std::byte> bytes;
};

// Lays the tensors out by element size, largest first, then by name, so
// every tensor starts at a multiple of its element size.
void writeTensors(const std::string& path,
                  std::span<const TensorToWrite> tensors,
                  const std::map<std::string, std::string>& metadata);

} // namespace Safetensors::Detail

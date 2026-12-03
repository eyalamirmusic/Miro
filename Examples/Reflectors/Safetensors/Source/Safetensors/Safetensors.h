#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// Reads and writes safetensors files, the format Hugging Face models ship
// their weights in: an 8-byte little-endian header length, a JSON header
// naming each tensor's dtype, shape and byte range, then one byte buffer.
// Spec: https://github.com/huggingface/safetensors (README, "Format").
//
// This header is the dynamic API, for a file whose contents are not known
// in advance: every tensor comes back as its dtype, shape and raw bytes.
// SafetensorsReflector.h loads the same files into plain C++ structs.

namespace Safetensors
{

// Tensor bytes are copied to and from memory unchanged, and the file is
// little-endian.
static_assert(std::endian::native == std::endian::little,
              "The safetensors example supports little-endian machines only");

// Every dtype whose elements are whole bytes. The sub-byte dtypes (F4,
// F6_E2M3, F6_E3M2) are rejected with a FormatError when read.
enum class DataType
{
    Bool,
    UInt8,
    Int8,
    Float8E5M2,
    Float8E4M3,
    Float8E8M0,
    Float8E4M3Fnuz,
    Float8E5M2Fnuz,
    Int16,
    UInt16,
    Float16,
    BFloat16,
    Int32,
    UInt32,
    Float32,
    Complex64,
    Float64,
    Int64,
    UInt64
};

// The dtype as the file spells it: "F32", "BF16", "F8_E4M3".
std::string_view getDataTypeName(DataType dataType);

std::size_t getDataTypeByteSize(DataType dataType);

// Thrown for a file that breaks the format or does not match the C++
// value it is loaded into. The message names the tensor and the rule.
class FormatError : public std::runtime_error
{
    using std::runtime_error::runtime_error;
};

// Row-major: the last dimension varies fastest. `bytes` holds exactly
// element count x dtype size bytes.
struct Tensor
{
    DataType dataType = DataType::Float32;
    std::vector<std::uint64_t> shape;
    std::vector<std::byte> bytes;
};

struct TensorFile
{
    std::map<std::string, Tensor> tensors;

    // The optional "__metadata__" object: free-form strings.
    std::map<std::string, std::string> metadata;
};

// Validates the whole header against the file size before reading any
// tensor, then reads each tensor with one read.
TensorFile readTensorFile(const std::string& path);

void writeTensorFile(const std::string& path, const TensorFile& file);

} // namespace Safetensors

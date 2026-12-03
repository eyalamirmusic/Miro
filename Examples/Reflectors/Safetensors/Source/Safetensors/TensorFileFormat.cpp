#include "TensorFileFormat.h"

#include <Miro/Json.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>

namespace Safetensors
{
namespace
{

struct DataTypeDescription
{
    DataType dataType;
    std::string_view name;
    std::size_t byteSize;
};

constexpr auto dataTypeDescriptions = std::array {
    DataTypeDescription {DataType::Bool, "BOOL", 1},
    DataTypeDescription {DataType::UInt8, "U8", 1},
    DataTypeDescription {DataType::Int8, "I8", 1},
    DataTypeDescription {DataType::Float8E5M2, "F8_E5M2", 1},
    DataTypeDescription {DataType::Float8E4M3, "F8_E4M3", 1},
    DataTypeDescription {DataType::Float8E8M0, "F8_E8M0", 1},
    DataTypeDescription {DataType::Float8E4M3Fnuz, "F8_E4M3FNUZ", 1},
    DataTypeDescription {DataType::Float8E5M2Fnuz, "F8_E5M2FNUZ", 1},
    DataTypeDescription {DataType::Int16, "I16", 2},
    DataTypeDescription {DataType::UInt16, "U16", 2},
    DataTypeDescription {DataType::Float16, "F16", 2},
    DataTypeDescription {DataType::BFloat16, "BF16", 2},
    DataTypeDescription {DataType::Int32, "I32", 4},
    DataTypeDescription {DataType::UInt32, "U32", 4},
    DataTypeDescription {DataType::Float32, "F32", 4},
    DataTypeDescription {DataType::Complex64, "C64", 8},
    DataTypeDescription {DataType::Float64, "F64", 8},
    DataTypeDescription {DataType::Int64, "I64", 8},
    DataTypeDescription {DataType::UInt64, "U64", 8},
};

const DataTypeDescription& getDataTypeDescription(DataType dataType)
{
    auto found = std::find_if(dataTypeDescriptions.begin(),
                              dataTypeDescriptions.end(),
                              [dataType](const DataTypeDescription& description)
                              { return description.dataType == dataType; });
    return *found;
}

} // namespace

std::string_view getDataTypeName(DataType dataType)
{
    return getDataTypeDescription(dataType).name;
}

std::size_t getDataTypeByteSize(DataType dataType)
{
    return getDataTypeDescription(dataType).byteSize;
}

} // namespace Safetensors

namespace Safetensors::Detail
{
namespace
{

constexpr auto headerLengthByteCount = sizeof(std::uint64_t);

// The reference implementation refuses larger headers.
constexpr auto maximumHeaderByteCount = std::uint64_t {100'000'000};

constexpr auto headerAlignment = std::size_t {8};
constexpr auto metadataKey = std::string_view {"__metadata__"};

std::string quote(std::string_view text)
{
    return "\"" + std::string {text} + "\"";
}

[[noreturn]] void throwTensorError(std::string_view name, const std::string& problem)
{
    throw FormatError {"Tensor " + quote(name) + " " + problem};
}

std::uint64_t multiplyWithoutOverflow(std::uint64_t left, std::uint64_t right)
{
    constexpr auto largest = std::numeric_limits<std::uint64_t>::max();

    if (left != 0 && right > largest / left)
        throw FormatError {"A tensor's size does not fit in 64 bits"};

    return left * right;
}

std::uint64_t getFileSize(std::ifstream& stream)
{
    stream.seekg(0, std::ios::end);
    auto endPosition = static_cast<std::streamoff>(stream.tellg());
    stream.seekg(0, std::ios::beg);
    return static_cast<std::uint64_t>(std::max(endPosition, std::streamoff {0}));
}

void readExactly(std::ifstream& stream, std::span<std::byte> destination)
{
    auto byteCount = static_cast<std::streamsize>(destination.size());
    stream.read(reinterpret_cast<char*>(destination.data()), byteCount);

    if (stream.gcount() != byteCount)
        throw FormatError {"The file ended before all of its bytes could be read"};
}

std::uint64_t readNonNegativeInteger(const Miro::Json::Value& value,
                                     std::string_view name,
                                     std::string_view field)
{
    if (!value.isInteger() || value.asInteger() < 0)
        throwTensorError(name,
                         "has a " + std::string {field}
                             + " entry that is not a non-negative integer");

    return static_cast<std::uint64_t>(value.asInteger());
}

const Miro::Json::Array& readArrayField(const Miro::Json::Object& entry,
                                        std::string_view name,
                                        std::string_view field)
{
    auto found = entry.find(field);

    if (found == entry.end() || !found->second.isArray())
        throwTensorError(name, "has no " + std::string {field} + " array");

    return found->second.asArray();
}

DataType readDataType(const Miro::Json::Object& entry, std::string_view name)
{
    auto found = entry.find("dtype");

    if (found == entry.end() || !found->second.isString())
        throwTensorError(name, "has no dtype string");

    const auto& spelling = found->second.asString();
    auto dataType = findDataTypeByName(spelling);

    if (!dataType)
        throwTensorError(name,
                         "has dtype " + quote(spelling)
                             + ", which this reader does not support");

    return *dataType;
}

TensorLocation readTensorLocation(const Miro::Json::Value& value,
                                  std::string_view name)
{
    if (!value.isObject())
        throwTensorError(name, "is not described by a JSON object");

    const auto& entry = value.asObject();
    auto location = TensorLocation {};
    location.dataType = readDataType(entry, name);

    for (const auto& dimension: readArrayField(entry, name, "shape"))
        location.shape.push_back(readNonNegativeInteger(dimension, name, "shape"));

    const auto& offsets = readArrayField(entry, name, "data_offsets");

    if (offsets.size() != 2)
        throwTensorError(name, "needs exactly two data_offsets");

    location.begin = readNonNegativeInteger(offsets[0], name, "data_offsets");
    location.end = readNonNegativeInteger(offsets[1], name, "data_offsets");

    if (location.end < location.begin)
        throwTensorError(name, "ends before it begins");

    auto expectedByteCount =
        calculateTensorByteCount(location.dataType, location.shape);

    if (location.end - location.begin != expectedByteCount)
        throwTensorError(name,
                         "covers " + std::to_string(location.end - location.begin)
                             + " bytes, but its dtype and shape need "
                             + std::to_string(expectedByteCount));

    return location;
}

std::map<std::string, std::string> readMetadata(const Miro::Json::Value& value)
{
    if (!value.isObject())
        throw FormatError {"__metadata__ is not a JSON object"};

    auto metadata = std::map<std::string, std::string> {};

    for (const auto& [key, entry]: value.asObject())
    {
        if (!entry.isString())
            throw FormatError {"__metadata__ entry " + quote(key)
                               + " is not a string"};

        metadata.emplace(key, entry.asString());
    }

    return metadata;
}

Miro::Json::Value parseHeaderJson(std::string_view text)
{
    if (text.empty() || text.front() != '{')
        throw FormatError {"The header does not start with '{'"};

    try
    {
        return Miro::Json::parse(text,
                                 Miro::Json::ParseOptions {.allowComments = false});
    }
    catch (const Miro::Json::Error& error)
    {
        throw FormatError {std::string {"The header is not valid JSON: "}
                           + error.what()};
    }
}

TensorFileHeader parseHeader(std::string_view text)
{
    auto json = parseHeaderJson(text);

    if (!json.isObject())
        throw FormatError {"The header is not a JSON object"};

    auto header = TensorFileHeader {};

    for (const auto& [name, value]: json.asObject())
    {
        if (name == metadataKey)
            header.metadata = readMetadata(value);
        else
            header.tensors.emplace(name, readTensorLocation(value, name));
    }

    return header;
}

using NamedLocation = std::pair<std::string_view, const TensorLocation*>;

std::vector<NamedLocation> sortByOffset(const TensorFileHeader& header)
{
    auto sorted = std::vector<NamedLocation> {};

    for (const auto& [name, location]: header.tensors)
        sorted.emplace_back(name, &location);

    std::sort(sorted.begin(),
              sorted.end(),
              [](const NamedLocation& left, const NamedLocation& right)
              {
                  return std::pair {left.second->begin, left.second->end}
                         < std::pair {right.second->begin, right.second->end};
              });

    return sorted;
}

// The spec requires the tensors to cover the byte buffer exactly: no
// overlaps, no gaps, nothing after the last one. A JSON key repeated in
// the header drops one of the two tensors and so leaves a gap here.
void checkTensorsCoverByteBuffer(const TensorFileHeader& header,
                                 std::uint64_t byteBufferSize)
{
    auto expectedBegin = std::uint64_t {0};

    for (const auto& [name, location]: sortByOffset(header))
    {
        if (location->end > byteBufferSize)
            throwTensorError(name,
                             "ends at byte " + std::to_string(location->end)
                                 + ", past the end of the file's "
                                 + std::to_string(byteBufferSize) + "-byte buffer");

        if (location->begin < expectedBegin)
            throwTensorError(name, "overlaps the tensor before it");

        if (location->begin > expectedBegin)
            throwTensorError(name,
                             "begins at byte " + std::to_string(location->begin)
                                 + ", leaving a gap after byte "
                                 + std::to_string(expectedBegin));

        expectedBegin = location->end;
    }

    if (expectedBegin != byteBufferSize)
        throw FormatError {"The last "
                           + std::to_string(byteBufferSize - expectedBegin)
                           + " bytes of the file belong to no tensor"};
}

std::uint64_t readHeaderByteCount(std::ifstream& stream, std::uint64_t fileSize)
{
    if (fileSize < headerLengthByteCount)
        throw FormatError {"The file is too short to hold the header length"};

    auto headerByteCount = std::uint64_t {0};
    readExactly(
        stream,
        std::as_writable_bytes(std::span<std::uint64_t> {&headerByteCount, 1}));

    if (headerByteCount > maximumHeaderByteCount)
        throw FormatError {"The header length " + std::to_string(headerByteCount)
                           + " is over the format's limit"};

    if (headerByteCount > fileSize - headerLengthByteCount)
        throw FormatError {"The header length " + std::to_string(headerByteCount)
                           + " runs past the end of the file"};

    return headerByteCount;
}

Miro::Json::Value makeIntegerArray(std::span<const std::uint64_t> numbers)
{
    auto array = Miro::Json::Array {};

    for (auto number: numbers)
        array.add(Miro::Json::Value {number});

    return array;
}

Miro::Json::Value describeTensor(DataType dataType,
                                 std::span<const std::uint64_t> shape,
                                 std::uint64_t begin,
                                 std::uint64_t end)
{
    auto offsets = std::array {begin, end};
    auto entry = Miro::Json::Object {};
    entry.emplace("dtype", std::string {getDataTypeName(dataType)});
    entry.emplace("shape", makeIntegerArray(shape));
    entry.emplace("data_offsets", makeIntegerArray(offsets));
    return entry;
}

void checkTensorToWrite(const TensorToWrite& tensor)
{
    if (tensor.name == metadataKey)
        throw FormatError {"A tensor cannot be named __metadata__"};

    auto expectedByteCount = calculateTensorByteCount(tensor.dataType, tensor.shape);

    if (tensor.bytes.size() != expectedByteCount)
        throwTensorError(tensor.name,
                         "holds " + std::to_string(tensor.bytes.size())
                             + " bytes, but its dtype and shape need "
                             + std::to_string(expectedByteCount));
}

std::vector<const TensorToWrite*>
    sortForLayout(std::span<const TensorToWrite> tensors)
{
    auto sorted = std::vector<const TensorToWrite*> {};

    for (const auto& tensor: tensors)
        sorted.push_back(&tensor);

    std::sort(sorted.begin(),
              sorted.end(),
              [](const TensorToWrite* left, const TensorToWrite* right)
              {
                  auto leftSize = getDataTypeByteSize(left->dataType);
                  auto rightSize = getDataTypeByteSize(right->dataType);

                  if (leftSize != rightSize)
                      return leftSize > rightSize;

                  return left->name < right->name;
              });

    return sorted;
}

Miro::Json::Object
    describeMetadata(const std::map<std::string, std::string>& metadata)
{
    auto metadataObject = Miro::Json::Object {};

    for (const auto& [key, value]: metadata)
        metadataObject.emplace(key, value);

    return metadataObject;
}

void addTensorDescriptions(Miro::Json::Object& json,
                           std::span<const TensorToWrite* const> layout)
{
    auto offset = std::uint64_t {0};

    for (const auto* tensor: layout)
    {
        auto end = offset + tensor->bytes.size();
        auto description =
            describeTensor(tensor->dataType, tensor->shape, offset, end);
        auto isNew =
            json.emplace(std::string {tensor->name}, std::move(description)).second;

        if (!isNew)
            throwTensorError(tensor->name, "is listed twice");

        offset = end;
    }
}

std::string padWithSpacesToAlignment(std::string text)
{
    auto paddedSize =
        (text.size() + headerAlignment - 1) / headerAlignment * headerAlignment;
    text.resize(paddedSize, ' ');
    return text;
}

std::string printHeader(std::span<const TensorToWrite* const> layout,
                        const std::map<std::string, std::string>& metadata)
{
    auto json = Miro::Json::Object {};

    if (!metadata.empty())
        json.emplace(std::string {metadataKey}, describeMetadata(metadata));

    addTensorDescriptions(json, layout);
    return padWithSpacesToAlignment(Miro::Json::print(json));
}

void writeBytes(std::ofstream& stream, std::span<const std::byte> bytes)
{
    auto byteCount = static_cast<std::streamsize>(bytes.size());
    stream.write(reinterpret_cast<const char*>(bytes.data()), byteCount);
}

} // namespace

std::optional<DataType> findDataTypeByName(std::string_view name)
{
    for (const auto& description: dataTypeDescriptions)
    {
        if (description.name == name)
            return description.dataType;
    }

    return std::nullopt;
}

std::uint64_t calculateTensorByteCount(DataType dataType,
                                       std::span<const std::uint64_t> shape)
{
    auto byteCount = std::uint64_t {getDataTypeByteSize(dataType)};

    for (auto dimension: shape)
        byteCount = multiplyWithoutOverflow(byteCount, dimension);

    return byteCount;
}

TensorFileReader::TensorFileReader(const std::string& path)
    : stream(path, std::ios::binary)
{
    if (!stream)
        throw FormatError {"Cannot open " + quote(path)};

    auto fileSize = getFileSize(stream);
    auto headerByteCount = readHeaderByteCount(stream, fileSize);

    auto headerText = std::string(static_cast<std::size_t>(headerByteCount), '\0');
    readExactly(stream, std::as_writable_bytes(std::span<char> {headerText}));

    header = parseHeader(headerText);
    byteBufferStart = headerLengthByteCount + headerByteCount;
    checkTensorsCoverByteBuffer(header, fileSize - byteBufferStart);
}

const TensorFileHeader& TensorFileReader::getHeader() const
{
    return header;
}

void TensorFileReader::readTensorBytes(std::string_view name,
                                       const TensorLocation& location,
                                       std::span<std::byte> destination)
{
    if (destination.size() != location.end - location.begin)
        throwTensorError(name, "does not fit the memory it is being read into");

    if (destination.empty())
        return;

    auto position = static_cast<std::streamoff>(byteBufferStart + location.begin);
    stream.seekg(position);
    readExactly(stream, destination);
}

void writeTensors(const std::string& path,
                  std::span<const TensorToWrite> tensors,
                  const std::map<std::string, std::string>& metadata)
{
    for (const auto& tensor: tensors)
        checkTensorToWrite(tensor);

    auto layout = sortForLayout(tensors);
    auto headerText = printHeader(layout, metadata);
    auto headerByteCount = std::uint64_t {headerText.size()};

    auto stream = std::ofstream {path, std::ios::binary | std::ios::trunc};

    if (!stream)
        throw FormatError {"Cannot create " + quote(path)};

    writeBytes(stream,
               std::as_bytes(std::span<const std::uint64_t> {&headerByteCount, 1}));
    writeBytes(stream, std::as_bytes(std::span<const char> {headerText}));

    for (const auto* tensor: layout)
        writeBytes(stream, tensor->bytes);

    if (!stream.flush())
        throw FormatError {"Writing " + quote(path) + " failed"};
}

} // namespace Safetensors::Detail

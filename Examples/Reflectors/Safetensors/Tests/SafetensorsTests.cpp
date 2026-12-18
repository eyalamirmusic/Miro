#include <Safetensors/Safetensors.h>
#include <Safetensors/SafetensorsReflector.h>

#include <NanoTest/NanoTest.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace nano;

namespace
{

struct Vec3
{
    bool operator==(const Vec3&) const = default;

    MIRO_REFLECT(x, y, z)

    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Linear
{
    bool operator==(const Linear&) const = default;

    MIRO_REFLECT(weight, bias)

    std::vector<float> weight;
    std::vector<float> bias;
};

struct Model
{
    bool operator==(const Model&) const = default;

    MIRO_REFLECT_MEMBERS(
        weights, "weights", tokenIds, "token_ids", layers, "layers", scale, "scale")

    std::vector<float> weights;
    std::vector<std::int64_t> tokenIds;
    std::vector<Linear> layers;
    double scale = 0.0;
};

struct Matrix
{
    MIRO_REFLECT(values)

    std::vector<float> values;
};

struct PositionsOnly
{
    MIRO_REFLECT(positions)

    std::vector<Vec3> positions;
};

struct ScaleOnly
{
    MIRO_REFLECT(scale)

    double scale = 0.0;
};

struct WeightsAsDoubles
{
    MIRO_REFLECT(weights)

    std::vector<double> weights;
};

struct Named
{
    MIRO_REFLECT(name)

    std::string name;
};

constexpr auto vertexCount = std::size_t {1000};
constexpr auto tokenCount = std::size_t {37};
constexpr auto weightStep = 0.5f;
constexpr auto modelScale = 0.125;
constexpr auto layerWidth = std::size_t {4};
constexpr auto layerCount = std::size_t {3};
constexpr auto positionCount = std::size_t {2};
constexpr auto fieldsPerPosition = std::size_t {3};

Model makeModel()
{
    auto model = Model {};
    model.scale = modelScale;

    for (auto i = std::size_t {0}; i < vertexCount; ++i)
    {
        auto step = static_cast<float>(i);
        model.weights.push_back(step * weightStep);
    }

    for (auto i = std::size_t {0}; i < tokenCount; ++i)
        model.tokenIds.push_back(static_cast<std::int64_t>(i * i) - 100);

    for (auto layer = std::size_t {0}; layer < layerCount; ++layer)
    {
        auto linear = Linear {};

        for (auto i = std::size_t {0}; i < layerWidth * layerWidth; ++i)
            linear.weight.push_back(static_cast<float>(layer * 100 + i));

        linear.bias.assign(layerWidth, static_cast<float>(layer));
        model.layers.push_back(linear);
    }

    return model;
}

std::vector<std::byte> readFileBytes(const std::string& path)
{
    auto stream = std::ifstream {path, std::ios::binary};
    auto characters = std::vector<char> {std::istreambuf_iterator<char> {stream},
                                         std::istreambuf_iterator<char> {}};
    auto bytes = std::vector<std::byte>(characters.size());
    std::memcpy(bytes.data(), characters.data(), characters.size());
    return bytes;
}

void writeFileBytes(const std::string& path, std::span<const std::byte> bytes)
{
    auto stream = std::ofstream {path, std::ios::binary | std::ios::trunc};
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
}

template <typename Number>
std::vector<std::byte> toBytes(const std::vector<Number>& numbers)
{
    auto bytes = std::vector<std::byte>(numbers.size() * sizeof(Number));
    std::memcpy(bytes.data(), numbers.data(), bytes.size());
    return bytes;
}

// A file built by hand: the header length, the header text as given and
// `bufferSize` bytes of buffer. Used to break one rule at a time.
void writeHandMadeFile(const std::string& path,
                       const std::string& header,
                       std::size_t bufferSize)
{
    auto headerLength = static_cast<std::uint64_t>(header.size());
    auto bytes =
        std::vector<std::byte>(sizeof(headerLength) + header.size() + bufferSize);
    std::memcpy(bytes.data(), &headerLength, sizeof(headerLength));
    std::memcpy(bytes.data() + sizeof(headerLength), header.data(), header.size());
    writeFileBytes(path, bytes);
}

template <typename Action>
std::string getFormatErrorMessage(Action&& action)
{
    try
    {
        action();
    }
    catch (const Safetensors::FormatError& error)
    {
        return error.what();
    }

    return {};
}

bool contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

std::string readHandMadeFileError(const std::string& header, std::size_t bufferSize)
{
    auto path = std::string {"MiroSafetensorsTests-hand-made.safetensors"};
    writeHandMadeFile(path, header, bufferSize);
    auto message =
        getFormatErrorMessage([&path] { Safetensors::readTensorFile(path); });
    std::remove(path.c_str());
    return message;
}

auto dynamicFileRoundTrips = test(
    "Safetensors: tensors of several dtypes, half floats included, round-trip") = []
{
    using Safetensors::DataType;

    auto halfFloatBytes = std::vector<std::byte> {
        std::byte {0x00}, std::byte {0x3C}, std::byte {0x00}, std::byte {0xC0}};
    auto brainFloatBytes = std::vector<std::byte> {
        std::byte {0x80}, std::byte {0x3F}, std::byte {0x00}, std::byte {0x40}};

    auto file = Safetensors::TensorFile {};
    file.metadata = {{"format", "pt"}, {"origin", "MiroSafetensorsTests"}};
    file.tensors["embedding.weight"] = {
        DataType::Float32, {2, 3}, toBytes(std::vector<float> {1, 2, 3, 4, 5, 6})};
    file.tensors["half"] = {DataType::Float16, {2}, halfFloatBytes};
    file.tensors["brain"] = {DataType::BFloat16, {1, 2}, brainFloatBytes};
    file.tensors["ids"] = {
        DataType::Int64, {3}, toBytes(std::vector<std::int64_t> {-1, 0, 1})};
    file.tensors["mask"] = {
        DataType::UInt8, {5}, toBytes(std::vector<std::uint8_t> {1, 0, 1, 1, 0})};
    file.tensors["scalar"] = {
        DataType::Float64, {}, toBytes(std::vector<double> {2.5})};
    file.tensors["empty"] = {DataType::Float32, {0, 4}, {}};

    auto path = std::string {"MiroSafetensorsTests-dynamic.safetensors"};
    Safetensors::writeTensorFile(path, file);
    auto loaded = Safetensors::readTensorFile(path);
    std::remove(path.c_str());

    check(loaded.metadata == file.metadata);
    check(loaded.tensors.size() == file.tensors.size());

    for (const auto& [name, tensor]: file.tensors)
    {
        const auto& loadedTensor = loaded.tensors.at(name);
        check(loadedTensor.dataType == tensor.dataType);
        check(loadedTensor.shape == tensor.shape);
        check(loadedTensor.bytes == tensor.bytes);
    }
};

auto tinyFileHasPinnedBytes =
    test("Safetensors: a one-tensor file has exactly the bytes the spec gives") = []
{
    auto file = Safetensors::TensorFile {};
    file.metadata = {{"format", "pt"}};
    file.tensors["x"] = {Safetensors::DataType::Float32,
                         {2},
                         toBytes(std::vector<float> {1.0f, -2.0f})};

    auto path = std::string {"MiroSafetensorsTests-tiny.safetensors"};
    Safetensors::writeTensorFile(path, file);
    auto written = readFileBytes(path);
    std::remove(path.c_str());

    // 85 bytes of JSON padded with spaces to 88 (0x58), a multiple of 8;
    // then 1.0f and -2.0f, little-endian.
    auto expectedHeader = std::string {
        "{\"__metadata__\":{\"format\":\"pt\"},"
        "\"x\":{\"data_offsets\":[0,8],\"dtype\":\"F32\",\"shape\":[2]}}   "};
    auto expected = std::vector<std::byte> {std::byte {0x58},
                                            std::byte {0},
                                            std::byte {0},
                                            std::byte {0},
                                            std::byte {0},
                                            std::byte {0},
                                            std::byte {0},
                                            std::byte {0}};

    for (auto character: expectedHeader)
        expected.push_back(static_cast<std::byte>(character));

    for (auto value: {0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0xC0})
        expected.push_back(static_cast<std::byte>(value));

    check(expectedHeader.size() == 88);
    check(written == expected);
};

auto reflectedModelRoundTrips =
    test("Safetensors: a reflected model round-trips, each array in one call") = []
{
    auto path = std::string {"MiroSafetensorsTests-model.safetensors"};
    auto saved = makeModel();
    auto written = Safetensors::saveToTensorFile(path, saved);

    // weights, token_ids, scale, and a weight and bias per layer.
    constexpr auto topLevelTensorCount = std::size_t {3};
    constexpr auto tensorsPerLayer = std::size_t {2};
    auto tensorCount = topLevelTensorCount + layerCount * tensorsPerLayer;

    check(written.bulkTransferCount == tensorCount);
    check(written.elementVisitCount == 0);

    auto loaded = Model {};
    auto read = Safetensors::loadFromTensorFile(path, loaded);

    check(read.bulkTransferCount == tensorCount);
    check(read.elementVisitCount == 0);
    check(loaded == saved);

    auto file = Safetensors::readTensorFile(path);
    std::remove(path.c_str());

    check(file.tensors.size() == tensorCount);
    check(file.tensors.at("token_ids").dataType == Safetensors::DataType::Int64);
    check(file.tensors.at("layers.2.weight").shape
          == std::vector<std::uint64_t> {layerWidth * layerWidth});
    check(file.tensors.at("scale").shape.empty());
    check(file.tensors.at("scale").dataType == Safetensors::DataType::Float64);
};

auto declinedHooksVisitEveryNumber = test(
    "Safetensors: with the hooks declined the same file loads one number at a time") =
    []
{
    auto path = std::string {"MiroSafetensorsTests-declined.safetensors"};
    auto saved = makeModel();
    Safetensors::saveToTensorFile(path, saved);

    auto loaded = Model {};
    auto read = Safetensors::loadFromTensorFile(
        path, loaded, Safetensors::PackedHooks::declined);
    std::remove(path.c_str());

    auto elementCount = saved.weights.size() + saved.tokenIds.size()
                        + layerCount * (layerWidth * layerWidth + layerWidth);

    // The scale is a single number, read in one call either way.
    check(read.bulkTransferCount == 1);
    check(read.elementVisitCount == elementCount);
    check(loaded == saved);
};

auto matrixLoadsFlattened = test(
    "Safetensors: a 2-D tensor loads into a std::vector of numbers row-major") = []
{
    auto file = Safetensors::TensorFile {};
    file.tensors["values"] = {Safetensors::DataType::Float32,
                              {2, 3},
                              toBytes(std::vector<float> {1, 2, 3, 4, 5, 6})};

    auto path = std::string {"MiroSafetensorsTests-matrix.safetensors"};
    Safetensors::writeTensorFile(path, file);

    auto matrix = Matrix {};
    auto read = Safetensors::loadFromTensorFile(path, matrix);
    std::remove(path.c_str());

    check(read.bulkTransferCount == 1);
    check(matrix.values == std::vector<float> {1, 2, 3, 4, 5, 6});
};

PositionsOnly makePositions()
{
    auto positions = PositionsOnly {};

    for (auto i = std::size_t {0}; i < positionCount; ++i)
    {
        auto step = static_cast<float>(i);
        positions.positions.push_back(Vec3 {step, -step, step * weightStep});
    }

    return positions;
}

auto vectorOfStructsIsOneTensorPerNumber =
    test("Safetensors: a vector of number-only structs is walked, one [] tensor per "
         "field") = []
{
    auto path = std::string {"MiroSafetensorsTests-positions.safetensors"};
    auto saved = makePositions();
    auto written = Safetensors::saveToTensorFile(path, saved);

    auto loaded = PositionsOnly {};
    auto read = Safetensors::loadFromTensorFile(path, loaded);
    auto file = Safetensors::readTensorFile(path);
    std::remove(path.c_str());

    auto tensorCount = positionCount * fieldsPerPosition;
    check(written.bulkTransferCount == tensorCount);
    check(read.bulkTransferCount == tensorCount);
    check(loaded.positions == saved.positions);
    check(file.tensors.size() == tensorCount);
    check(file.tensors.at("positions.1.y").shape.empty());
    check(file.tensors.at("positions.1.y").dataType
          == Safetensors::DataType::Float32);
};

auto oneTensorDoesNotLoadIntoVectorOfStructs = test(
    "Safetensors: one [n, 3] tensor does not load into a vector of structs") = []
{
    auto file = Safetensors::TensorFile {};
    auto numbers = std::vector<float>(positionCount * fieldsPerPosition, 1.0f);
    file.tensors["positions"] = {Safetensors::DataType::Float32,
                                 {positionCount, fieldsPerPosition},
                                 toBytes(numbers)};

    auto path = std::string {"MiroSafetensorsTests-one-tensor.safetensors"};
    Safetensors::writeTensorFile(path, file);

    auto taken = PositionsOnly {};
    auto takenMessage =
        getFormatErrorMessage([&] { Safetensors::loadFromTensorFile(path, taken); });

    auto declined = PositionsOnly {};
    auto declinedMessage = getFormatErrorMessage(
        [&]
        {
            Safetensors::loadFromTensorFile(
                path, declined, Safetensors::PackedHooks::declined);
        });
    std::remove(path.c_str());

    check(contains(takenMessage, "\"positions.0\""));
    check(declinedMessage == takenMessage);
};

auto truncatedFileIsRejected =
    test("Safetensors: a file cut short is rejected before any tensor is read") = []
{
    auto path = std::string {"MiroSafetensorsTests-truncated.safetensors"};
    Safetensors::saveToTensorFile(path, makeModel());

    auto bytes = readFileBytes(path);
    constexpr auto bytesCutOff = std::size_t {5};
    writeFileBytes(path, std::span {bytes}.first(bytes.size() - bytesCutOff));

    auto model = Model {};
    auto message =
        getFormatErrorMessage([&] { Safetensors::loadFromTensorFile(path, model); });

    constexpr auto lengthOnlyByteCount = std::size_t {4};
    writeFileBytes(path, std::span {bytes}.first(lengthOnlyByteCount));
    auto shortMessage =
        getFormatErrorMessage([&] { Safetensors::readTensorFile(path); });
    std::remove(path.c_str());

    check(contains(message, "past the end"));
    check(model.weights.empty());
    check(contains(shortMessage, "too short"));
};

auto offsetsPastTheEndAreRejected =
    test("Safetensors: offsets past the end of the file are rejected") = []
{
    auto message = readHandMadeFileError(
        R"({"a":{"dtype":"F32","shape":[100],"data_offsets":[0,400]}})", 8);

    check(contains(message, "past the end"));
};

auto overlappingTensorsAreRejected =
    test("Safetensors: overlapping tensors and gaps are rejected") = []
{
    auto overlap = readHandMadeFileError(
        R"({"a":{"dtype":"F32","shape":[2],"data_offsets":[0,8]},)"
        R"("b":{"dtype":"F32","shape":[2],"data_offsets":[4,12]}})",
        12);
    auto gap = readHandMadeFileError(
        R"({"a":{"dtype":"F32","shape":[1],"data_offsets":[4,8]}})", 8);
    auto trailing = readHandMadeFileError(
        R"({"a":{"dtype":"F32","shape":[1],"data_offsets":[0,4]}})", 8);

    check(contains(overlap, "overlaps"));
    check(contains(gap, "gap"));
    check(contains(trailing, "belong to no tensor"));
};

auto duplicateNamesAreRejected =
    test("Safetensors: a tensor named twice leaves a gap and is rejected") = []
{
    auto message = readHandMadeFileError(
        R"({"a":{"dtype":"F32","shape":[1],"data_offsets":[0,4]},)"
        R"("a":{"dtype":"F32","shape":[1],"data_offsets":[4,8]}})",
        8);

    check(!message.empty());
};

auto malformedHeadersAreRejected = test(
    "Safetensors: a header that is not JSON, or breaks a rule, is rejected") = []
{
    auto notJson = readHandMadeFileError("{not json at all", 0);
    auto notObject = readHandMadeFileError("[1, 2]", 0);
    auto sizeMismatch = readHandMadeFileError(
        R"({"a":{"dtype":"F32","shape":[3],"data_offsets":[0,8]}})", 8);
    auto unknownDataType = readHandMadeFileError(
        R"({"a":{"dtype":"F4","shape":[2],"data_offsets":[0,1]}})", 1);
    auto badMetadata = readHandMadeFileError(R"({"__metadata__":{"epoch":3}})", 0);
    auto negativeShape = readHandMadeFileError(
        R"({"a":{"dtype":"F32","shape":[-1],"data_offsets":[0,0]}})", 0);

    check(contains(notJson, "not valid JSON"));
    check(contains(notObject, "start with '{'"));
    check(contains(sizeMismatch, "need 12"));
    check(contains(unknownDataType, "\"F4\""));
    check(contains(badMetadata, "not a string"));
    check(contains(negativeShape, "non-negative"));
};

auto hugeHeaderLengthIsRejected = test(
    "Safetensors: a header length past the limit is rejected, not allocated") = []
{
    constexpr auto hugeHeaderLength = std::uint64_t {1} << 62;
    auto bytes = std::vector<std::byte>(sizeof(hugeHeaderLength));
    std::memcpy(bytes.data(), &hugeHeaderLength, sizeof(hugeHeaderLength));

    auto path = std::string {"MiroSafetensorsTests-huge.safetensors"};
    writeFileBytes(path, bytes);
    auto message = getFormatErrorMessage([&] { Safetensors::readTensorFile(path); });
    std::remove(path.c_str());

    check(contains(message, "over the format's limit"));
};

auto mismatchedMembersAreRejected = test(
    "Safetensors: a dtype, shape or name that does not fit the struct is rejected") =
    []
{
    auto path = std::string {"MiroSafetensorsTests-mismatch.safetensors"};
    Safetensors::saveToTensorFile(path, makeModel());

    auto asDoubles = WeightsAsDoubles {};
    auto dataTypeMessage = getFormatErrorMessage(
        [&] { Safetensors::loadFromTensorFile(path, asDoubles); });

    auto file = Safetensors::TensorFile {};
    file.tensors["scale"] = {Safetensors::DataType::Float64,
                             {2, 4},
                             toBytes(std::vector<double>(8, 1.0))};
    Safetensors::writeTensorFile(path, file);

    auto scaleOnly = ScaleOnly {};
    auto shapeMessage = getFormatErrorMessage(
        [&] { Safetensors::loadFromTensorFile(path, scaleOnly); });

    auto model = Model {};
    auto missingMessage =
        getFormatErrorMessage([&] { Safetensors::loadFromTensorFile(path, model); });
    std::remove(path.c_str());

    check(
        contains(dataTypeMessage, "is F32 in the file, but the C++ number is F64"));
    check(contains(shapeMessage, "[2, 4]"));
    check(contains(missingMessage, "no tensor named \"weights\""));
};

auto stringsAreRejected = test("Safetensors: a string cannot be saved") = []
{
    auto path = std::string {"MiroSafetensorsTests-unsavable.safetensors"};
    auto named = Named {"terrain"};
    auto message =
        getFormatErrorMessage([&] { Safetensors::saveToTensorFile(path, named); });
    std::remove(path.c_str());

    check(contains(message, "\"name\""));
};

} // namespace

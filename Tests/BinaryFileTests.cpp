#include "PackedStructTestTypes.h"

#include <Miro/Reflect.h>

#include <NanoTest/NanoTest.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <variant>
#include <vector>

// A small binary file format written against the Reflector hooks, to show
// what they make possible: a std::vector<float> and a std::vector<Vec3>
// each reach the file as one block of bytes.
//
// The format has no keys. A value is stored as its bytes, in reflect
// order; a string or an array is a 64-bit count followed by its contents.

using namespace nano;
using namespace Miro;
using PackedStructTestTypes::Vec3;

namespace
{

struct Mesh
{
    bool operator==(const Mesh&) const = default;

    MIRO_REFLECT(name, revision, weights, positions)

    std::string name;
    std::int64_t revision = 0;
    std::vector<float> weights;
    std::vector<Vec3> positions;
};

struct BinaryFile
{
    std::vector<std::byte> bytes;
    std::size_t readPosition = 0;
    std::size_t packedArrayCalls = 0;
    std::size_t packedStructArrayCalls = 0;
    std::size_t elementVisits = 0;
};

std::size_t getUnreadByteCount(const BinaryFile& file)
{
    return file.bytes.size() - file.readPosition;
}

void appendBytes(BinaryFile& file, std::span<const std::byte> source)
{
    file.bytes.insert(file.bytes.end(), source.begin(), source.end());
}

// Leaves the destination alone when the file is too short to fill it.
void readBytes(BinaryFile& file, std::span<std::byte> destination)
{
    if (destination.size() > getUnreadByteCount(file))
        return;

    std::memcpy(destination.data(),
                file.bytes.data() + file.readPosition,
                destination.size());
    file.readPosition += destination.size();
}

enum class PackedHooks
{
    used,
    ignored
};

class BinaryFileReflector final : public Reflector
{
public:
    BinaryFileReflector(BinaryFile& fileToUse,
                        Options optsToUse,
                        PackedHooks packedHooksToUse)
        : Reflector(optsToUse)
        , file(fileToUse)
        , packedHooks(packedHooksToUse)
    {
        if (isLoading() && shape() == Shape::Array)
            transferNumber(elementCount);
    }

    void visit(PrimitiveRef ref) override
    {
        std::visit([this](auto* value) { transferPrimitive(*value); }, ref.data);
    }

    bool visitPacked(PackedArrayRef ref) override
    {
        if (packedHooks == PackedHooks::ignored)
            return false;

        ++file.packedArrayCalls;
        std::visit([this](auto elements)
                   { transferBytes(std::as_writable_bytes(elements)); },
                   ref.data);
        return true;
    }

    bool visitPackedStructs(PackedStructArrayRef ref) override
    {
        if (packedHooks == PackedHooks::ignored)
            return false;

        ++file.packedStructArrayCalls;
        transferBytes(ref.elementBytes);
        return true;
    }

    void resizeArray(std::size_t newSize) override
    {
        elementCount = newSize;
        transferNumber(elementCount);
    }

    std::size_t arraySize() const override
    {
        return static_cast<std::size_t>(elementCount);
    }

    ValueKind kind() const override
    {
        if (shape() == Shape::Array)
            return ValueKind::Array;

        if (shape() == Shape::Object)
            return ValueKind::Object;

        return ValueKind::Number;
    }

    void writeNull() override {}

    Reflector& atKey(std::string_view /*key*/, Options childOpts) override
    {
        return createChild(childOpts);
    }

    Reflector& atIndex(std::size_t /*index*/, Options childOpts) override
    {
        ++file.elementVisits;
        return createChild(childOpts);
    }

private:
    Reflector& createChild(const Options& childOpts)
    {
        child = std::make_unique<BinaryFileReflector>(file, childOpts, packedHooks);
        return *child;
    }

    void transferBytes(std::span<std::byte> bytes)
    {
        if (isSaving())
            appendBytes(file, bytes);
        else
            readBytes(file, bytes);
    }

    template <typename Number>
    void transferNumber(Number& number)
    {
        transferBytes(std::as_writable_bytes(std::span<Number> {&number, 1}));
    }

    template <typename Number>
    void transferPrimitive(Number& number)
    {
        transferNumber(number);
    }

    void transferPrimitive(std::string& text)
    {
        auto length = static_cast<std::uint64_t>(text.size());
        transferNumber(length);

        if (isLoading() && length <= getUnreadByteCount(file))
            text.resize(static_cast<std::size_t>(length));

        transferBytes(std::as_writable_bytes(std::span<char> {text}));
    }

    BinaryFile& file;
    PackedHooks packedHooks;
    std::uint64_t elementCount = 0;
    std::unique_ptr<BinaryFileReflector> child;
};

void writeToDisk(const std::string& path, const BinaryFile& file)
{
    auto stream = std::ofstream {path, std::ios::binary | std::ios::trunc};
    auto byteCount = static_cast<std::streamsize>(file.bytes.size());
    stream.write(reinterpret_cast<const char*>(file.bytes.data()), byteCount);
}

BinaryFile readFromDisk(const std::string& path)
{
    auto file = BinaryFile {};
    auto stream = std::ifstream {path, std::ios::binary | std::ios::ate};
    auto endPosition = stream.tellg();

    if (endPosition <= 0)
        return file;

    file.bytes.resize(static_cast<std::size_t>(endPosition));
    stream.seekg(0);
    stream.read(reinterpret_cast<char*>(file.bytes.data()), endPosition);
    return file;
}

template <typename T>
BinaryFile saveToDisk(const std::string& path, T& value, PackedHooks packedHooks)
{
    auto file = BinaryFile {};
    auto writer = BinaryFileReflector {
        file, Detail::topLevelOptions<T>(Mode::Save), packedHooks};
    Detail::reflectValue(writer, value);
    writeToDisk(path, file);
    return file;
}

template <typename T>
BinaryFile loadFromDisk(const std::string& path, T& value, PackedHooks packedHooks)
{
    auto file = readFromDisk(path);
    auto reader = BinaryFileReflector {
        file, Detail::topLevelOptions<T>(Mode::Load), packedHooks};
    Detail::reflectValue(reader, value);
    std::remove(path.c_str());
    return file;
}

constexpr auto vertexCount = std::size_t {1000};
constexpr auto meshRevision = std::int64_t {7};
constexpr auto countPrefixSize = sizeof(std::uint64_t);

Mesh makeMesh()
{
    auto mesh = Mesh {};
    mesh.name = "terrain";
    mesh.revision = meshRevision;

    for (auto i = std::size_t {0}; i < vertexCount; ++i)
    {
        auto step = static_cast<float>(i);
        mesh.weights.push_back(step * 0.5f);
        mesh.positions.push_back(Vec3 {step, step + 0.25f, -step});
    }

    return mesh;
}

std::size_t calculateMeshFileSize(const Mesh& mesh,
                                  std::size_t weightSize,
                                  std::size_t positionSize)
{
    auto nameSize = countPrefixSize + mesh.name.size();
    auto revisionSize = sizeof(mesh.revision);
    auto weightsSize = countPrefixSize + mesh.weights.size() * weightSize;
    auto positionsSize = countPrefixSize + mesh.positions.size() * positionSize;

    return nameSize + revisionSize + weightsSize + positionsSize;
}

auto meshRoundTripsThroughDisk = test(
    "Binary file: a mesh saved to disk loads back equal, each array one block") = []
{
    auto path = std::string {"MiroBinaryFileTests-packed.bin"};
    auto saved = makeMesh();
    auto written = saveToDisk(path, saved, PackedHooks::used);

    check(written.packedArrayCalls == 1);
    check(written.packedStructArrayCalls == 1);
    check(written.elementVisits == 0);
    check(written.bytes.size()
          == calculateMeshFileSize(saved, sizeof(float), sizeof(Vec3)));

    auto loaded = Mesh {};
    auto read = loadFromDisk(path, loaded, PackedHooks::used);

    check(read.bytes.size() == written.bytes.size());
    check(read.packedArrayCalls == 1);
    check(read.packedStructArrayCalls == 1);
    check(read.elementVisits == 0);
    check(loaded == saved);
};

auto meshWithoutPackedHooksIsLarger = test(
    "Binary file: without the packed hooks the same mesh is one visit per number") =
    []
{
    auto path = std::string {"MiroBinaryFileTests-unpacked.bin"};
    auto saved = makeMesh();
    auto written = saveToDisk(path, saved, PackedHooks::ignored);

    // A float field reaches visit() widened to a double.
    constexpr auto walkedWeightSize = sizeof(double);
    constexpr auto walkedPositionSize = 3 * sizeof(double);

    check(written.packedArrayCalls == 0);
    check(written.packedStructArrayCalls == 0);
    check(written.elementVisits == saved.weights.size() + saved.positions.size());
    check(written.bytes.size()
          == calculateMeshFileSize(saved, walkedWeightSize, walkedPositionSize));

    auto loaded = Mesh {};
    loadFromDisk(path, loaded, PackedHooks::ignored);

    check(loaded == saved);
};

} // namespace

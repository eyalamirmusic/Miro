#include "SafetensorsReflector.h"

#include "TensorFileFormat.h"

#include <array>
#include <cstring>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <variant>

namespace Safetensors::Detail
{
namespace
{

struct StorageDataType
{
    Miro::StorageType storageType;
    DataType dataType;
};

// The C++ number types a reflected field can hold, and their dtypes. bool,
// long double and std::string have no entry, so they are refused.
constexpr auto storageDataTypes = std::array {
    StorageDataType {Miro::StorageType::Int8, DataType::Int8},
    StorageDataType {Miro::StorageType::UInt8, DataType::UInt8},
    StorageDataType {Miro::StorageType::Int16, DataType::Int16},
    StorageDataType {Miro::StorageType::UInt16, DataType::UInt16},
    StorageDataType {Miro::StorageType::Int32, DataType::Int32},
    StorageDataType {Miro::StorageType::UInt32, DataType::UInt32},
    StorageDataType {Miro::StorageType::Int64, DataType::Int64},
    StorageDataType {Miro::StorageType::UInt64, DataType::UInt64},
    StorageDataType {Miro::StorageType::Float, DataType::Float32},
    StorageDataType {Miro::StorageType::Double, DataType::Float64},
};

std::optional<DataType> findDataTypeOfStorage(Miro::StorageType storageType)
{
    for (const auto& entry: storageDataTypes)
    {
        if (entry.storageType == storageType)
            return entry.dataType;
    }

    return std::nullopt;
}

template <typename Number>
DataType getDataTypeOfNumber()
{
    return *findDataTypeOfStorage(Miro::storageTypeOf<Number>());
}

std::string quote(std::string_view text)
{
    return "\"" + std::string {text} + "\"";
}

[[noreturn]] void throwFieldError(std::string_view path, const std::string& problem)
{
    throw FormatError {"Tensor " + quote(path) + " " + problem};
}

std::string describeShape(std::span<const std::uint64_t> shape)
{
    auto text = std::string {"["};

    for (auto i = std::size_t {0}; i < shape.size(); ++i)
    {
        if (i > 0)
            text += ", ";

        text += std::to_string(shape[i]);
    }

    return text + "]";
}

std::uint64_t calculateElementCount(std::span<const std::uint64_t> shape)
{
    auto elementCount = std::uint64_t {1};

    for (auto dimension: shape)
        elementCount *= dimension;

    return elementCount;
}

void checkDataTypesMatch(std::string_view path, DataType inFile, DataType inMemory)
{
    if (inFile != inMemory)
        throwFieldError(path,
                        "is " + std::string {getDataTypeName(inFile)}
                            + " in the file, but the C++ number is "
                            + std::string {getDataTypeName(inMemory)});
}

std::string appendPathSegment(std::string_view path, std::string_view segment)
{
    if (path.empty())
        return std::string {segment};

    return std::string {path} + "." + std::string {segment};
}

std::string getPathPrefixOfChildren(std::string_view path)
{
    if (path.empty())
        return {};

    return std::string {path} + ".";
}

struct PendingTensor
{
    std::string path;
    DataType dataType = DataType::Float32;
    std::vector<std::uint64_t> shape;
    std::span<const std::byte> bytes;
};

// A tensor whose numbers Miro visits one at a time because the reflector
// declined the whole block. It is read into `bytes` once and handed out number by number.
struct WalkedTensor
{
    std::string path;
    DataType dataType = DataType::Float32;
    std::vector<std::byte> bytes;
    std::size_t readPosition = 0;
};

using LocationReference = std::reference_wrapper<const TensorLocation>;

struct ReflectionSession
{
    std::optional<LocationReference> findTensorAt(std::string_view path) const
    {
        const auto& tensors = reader->getHeader().tensors;
        auto found = tensors.find(path);

        if (found == tensors.end())
            return std::nullopt;

        return std::cref(found->second);
    }

    bool hasTensorsBelow(std::string_view path) const
    {
        auto prefix = getPathPrefixOfChildren(path);
        const auto& tensors = reader->getHeader().tensors;
        auto first = tensors.lower_bound(prefix);
        return first != tensors.end() && first->first.starts_with(prefix);
    }

    bool hasTensorsAtOrBelow(std::string_view path) const
    {
        return findTensorAt(path).has_value() || hasTensorsBelow(path);
    }

    const TensorLocation& getTensorAt(std::string_view path) const
    {
        auto location = findTensorAt(path);

        if (!location)
            throw FormatError {"The file has no tensor named " + quote(path)};

        return *location;
    }

    PackedHooks packedHooks = PackedHooks::taken;
    TransferReport report;
    std::optional<TensorFileReader> reader;
    std::deque<PendingTensor> pendingTensors;
    std::deque<std::vector<std::byte>> savedScalarBytes;
    std::deque<WalkedTensor> walkedTensors;
};

std::span<std::byte> viewNumberBytes(const Miro::PrimitiveRef& ref,
                                     DataType dataType)
{
    return {static_cast<std::byte*>(ref.storage), getDataTypeByteSize(dataType)};
}

class WalkedElementReflector final : public Miro::Reflector
{
public:
    WalkedElementReflector(WalkedTensor& tensorToUse, Miro::Options optsToUse)
        : Reflector(optsToUse)
        , tensor(tensorToUse)
    {
    }

    void visit(Miro::PrimitiveRef ref) override
    {
        auto dataType = findDataTypeOfStorage(ref.storageType);

        if (!dataType)
            throwFieldError(tensor.path,
                            "is loaded into something that is not a number");

        checkDataTypesMatch(tensor.path, tensor.dataType, *dataType);
        auto destination = viewNumberBytes(ref, *dataType);

        if (destination.size() > tensor.bytes.size() - tensor.readPosition)
            throwFieldError(tensor.path,
                            "has fewer numbers than the C++ value it is loaded "
                            "into");

        std::memcpy(destination.data(),
                    tensor.bytes.data() + tensor.readPosition,
                    destination.size());
        tensor.readPosition += destination.size();
    }

    void writeNull() override
    {
        throwFieldError(tensor.path, "is loaded into something that can be null");
    }

    Miro::ValueKind kind() const override
    {
        if (shape() == Miro::Shape::Object)
            return Miro::ValueKind::Object;

        return Miro::ValueKind::Number;
    }

    Miro::Reflector& atKey(std::string_view /*key*/,
                           Miro::Options childOpts) override
    {
        child = std::make_unique<WalkedElementReflector>(tensor, childOpts);
        return *child;
    }

    Miro::Reflector& atIndex(std::size_t /*index*/,
                             Miro::Options /*childOpts*/) override
    {
        throwFieldError(tensor.path, "is loaded into nested arrays");
    }

private:
    WalkedTensor& tensor;
    std::unique_ptr<WalkedElementReflector> child;
};

// One slot of the reflected value, named by its dotted path: a struct
// member appends ".key", a vector element that is not a number appends
// ".index". A number, or a vector of numbers, is the tensor at the slot's
// path.
class TensorPathReflector final : public Miro::Reflector
{
public:
    TensorPathReflector(ReflectionSession& sessionToUse,
                        std::string pathToUse,
                        Miro::Options optsToUse)
        : Reflector(optsToUse)
        , session(sessionToUse)
        , path(std::move(pathToUse))
    {
    }

    void visit(Miro::PrimitiveRef ref) override
    {
        auto dataType = findDataTypeOfStorage(ref.storageType);

        if (!dataType)
            throwFieldError(path,
                            "would hold a value that is not a fixed-width number");

        auto numberBytes = viewNumberBytes(ref, *dataType);

        if (isSaving())
        {
            const auto& copy = session.savedScalarBytes.emplace_back(
                numberBytes.begin(), numberBytes.end());
            session.pendingTensors.push_back({path, *dataType, {}, copy});
        }
        else
        {
            const auto& location = session.getTensorAt(path);
            checkDataTypesMatch(path, location.dataType, *dataType);

            if (!location.shape.empty())
                throwFieldError(path,
                                "has shape " + describeShape(location.shape)
                                    + " in the file, but is loaded into a single "
                                      "number");

            session.reader->readTensorBytes(path, location, numberBytes);
        }

        ++session.report.bulkTransferCount;
        session.report.transferredByteCount += numberBytes.size();
    }

    void writeNull() override { throwFieldError(path, "would hold a null"); }

    Miro::ValueKind kind() const override
    {
        if (isLoading() && !session.hasTensorsAtOrBelow(path))
            return Miro::ValueKind::Absent;

        if (shape() == Miro::Shape::Array)
            return Miro::ValueKind::Array;

        if (shape() == Miro::Shape::Primitive)
            return Miro::ValueKind::Number;

        return Miro::ValueKind::Object;
    }

    Miro::VisitResult tryVisit(Miro::BlockRef block) override
    {
        auto* packed = std::get_if<Miro::PackedArrayRef>(&block.data);

        if (packed == nullptr || session.packedHooks == PackedHooks::declined)
            return Miro::VisitResult::declined;

        std::visit(
            [this](auto elements)
            {
                using Number = typename decltype(elements)::element_type;
                auto dataType = getDataTypeOfNumber<Number>();
                auto bytes = std::as_writable_bytes(elements);

                if (isSaving())
                    savePending(dataType, {elements.size()}, bytes);
                else
                    loadWhole(dataType, bytes);
            },
            packed->data);
        return Miro::VisitResult::handled;
    }

    // A slot that names a tensor has the tensor's element count, so a
    // vector of numbers takes any shape, flattened row-major. Any other
    // vector counts the consecutive ".index" children.
    std::size_t arraySize() const override
    {
        if (auto location = session.findTensorAt(path))
        {
            auto elementCount = calculateElementCount(location->get().shape);
            return static_cast<std::size_t>(elementCount);
        }

        if (!session.hasTensorsBelow(path))
            throw FormatError {"The file has no tensor named " + quote(path)
                               + " or below it"};

        auto count = std::size_t {0};

        while (session.hasTensorsAtOrBelow(
            appendPathSegment(path, std::to_string(count))))
            ++count;

        return count;
    }

    Miro::Vector<std::string> mapKeys() const override
    {
        auto keys = Miro::Vector<std::string> {};
        auto prefix = getPathPrefixOfChildren(path);
        const auto& tensors = session.reader->getHeader().tensors;

        for (auto entry = tensors.lower_bound(prefix);
             entry != tensors.end() && entry->first.starts_with(prefix);
             ++entry)
        {
            auto rest = std::string_view {entry->first}.substr(prefix.size());
            auto segment = std::string {rest.substr(0, rest.find('.'))};

            if (keys.empty() || keys.back() != segment)
                keys.add(std::move(segment));
        }

        return keys;
    }

    Miro::Reflector& atKey(std::string_view key, Miro::Options childOpts) override
    {
        return createChild(appendPathSegment(path, key), childOpts);
    }

    Miro::Reflector& atIndex(std::size_t index, Miro::Options childOpts) override
    {
        if (isLoading() && session.findTensorAt(path))
            return walkElement(index, childOpts);

        return createChild(appendPathSegment(path, std::to_string(index)),
                           childOpts);
    }

private:
    Miro::Reflector& createChild(std::string childPath, Miro::Options childOpts)
    {
        child = std::make_unique<TensorPathReflector>(
            session, std::move(childPath), childOpts);
        return *child;
    }

    Miro::Reflector& walkElement(std::size_t index, Miro::Options childOpts)
    {
        if (childOpts.shape != Miro::Shape::Primitive)
        {
            auto firstElementPath = appendPathSegment(path, "0");
            throwFieldError(path,
                            "is one tensor in the file, but is loaded into a "
                            "vector of structs or arrays, which loads from "
                            "tensors named "
                                + quote(firstElementPath) + " and so on");
        }

        if (session.packedHooks == PackedHooks::taken)
            throwFieldError(path,
                            "is loaded into a vector whose elements are not "
                            "fixed-width numbers");

        if (index == 0)
            beginWalk();

        ++session.report.elementVisitCount;
        elementChild = std::make_unique<WalkedElementReflector>(
            session.walkedTensors.back(), childOpts);
        return *elementChild;
    }

    void beginWalk()
    {
        const auto& location = session.getTensorAt(path);
        auto& tensor = session.walkedTensors.emplace_back();
        tensor.path = path;
        tensor.dataType = location.dataType;
        tensor.bytes.resize(static_cast<std::size_t>(location.end - location.begin));
        session.reader->readTensorBytes(path, location, tensor.bytes);
        session.report.transferredByteCount += tensor.bytes.size();
    }

    void savePending(DataType dataType,
                     std::vector<std::uint64_t> shape,
                     std::span<const std::byte> bytes)
    {
        session.pendingTensors.push_back({path, dataType, std::move(shape), bytes});
        ++session.report.bulkTransferCount;
        session.report.transferredByteCount += bytes.size();
    }

    void loadWhole(DataType dataType, std::span<std::byte> destination)
    {
        const auto& location = session.getTensorAt(path);
        checkDataTypesMatch(path, location.dataType, dataType);
        session.reader->readTensorBytes(path, location, destination);
        ++session.report.bulkTransferCount;
        session.report.transferredByteCount += destination.size();
    }

    ReflectionSession& session;
    std::string path;
    std::unique_ptr<TensorPathReflector> child;
    std::unique_ptr<WalkedElementReflector> elementChild;
};

void checkTopLevelShape(Miro::Shape shape)
{
    if (shape != Miro::Shape::Object && shape != Miro::Shape::Map)
        throw FormatError {"A safetensors file is a set of named tensors, so the "
                           "top-level value must be a struct or a std::map"};
}

void checkWalkedTensorsFullyRead(const ReflectionSession& session)
{
    for (const auto& tensor: session.walkedTensors)
    {
        if (tensor.readPosition != tensor.bytes.size())
            throwFieldError(tensor.path,
                            "has more numbers than the C++ value it is loaded "
                            "into");
    }
}

} // namespace

TransferReport saveReflected(const std::string& path,
                             Miro::Options rootOptions,
                             const ReflectRoot& reflectRoot)
{
    checkTopLevelShape(rootOptions.shape);
    auto session = ReflectionSession {};

    {
        auto root = TensorPathReflector {session, {}, rootOptions};
        reflectRoot(root);
    }

    auto tensors = std::vector<TensorToWrite> {};

    for (const auto& pending: session.pendingTensors)
        tensors.push_back(
            {pending.path, pending.dataType, pending.shape, pending.bytes});

    writeTensors(path, tensors, {});
    return session.report;
}

TransferReport loadReflected(const std::string& path,
                             Miro::Options rootOptions,
                             PackedHooks packedHooks,
                             const ReflectRoot& reflectRoot)
{
    checkTopLevelShape(rootOptions.shape);
    auto session = ReflectionSession {};
    session.packedHooks = packedHooks;
    session.reader.emplace(path);

    {
        auto root = TensorPathReflector {session, {}, rootOptions};
        reflectRoot(root);
    }

    checkWalkedTensorsFullyRead(session);
    return session.report;
}

} // namespace Safetensors::Detail

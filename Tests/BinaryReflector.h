#pragma once

// A compact binary format for Miro-reflected types, written entirely
// against the public Reflector interface (<Miro/Reflect.h>): no library
// change, nothing from Miro::Detail.
//
//   auto bytes = MiroBinary::toBinary(value);
//   auto copy = MiroBinary::createFromBinary<T>(bytes);
//
// ---------------------------------------------------------------------
// Format
// ---------------------------------------------------------------------
// Positional and schema-less on the wire: fields go in reflect() order
// and nothing else identifies them. Every multi-byte quantity is fixed
// width, little-endian. There is no header, magic or version: the bytes
// are exactly the encoding of the top-level value.
//
//   value   := bool | int | float | double | string | struct | array
//   bool    := u8, 0 or 1 (any other byte is rejected on load)
//   int     := the field's own width, two's complement: int8_t / uint8_t
//              is 1 byte, int16_t 2, int / int32_t 4, int64_t 8. `long`
//              follows the platform (4 bytes on Windows, 8 elsewhere),
//              so use fixed-width types for files that cross platforms.
//   float   := 4 bytes, the IEEE-754 binary32 bit pattern
//   double  := 8 bytes, the IEEE-754 binary64 bit pattern (NaN payloads,
//              +-inf and -0.0 survive bit for bit)
//   string  := u32 byteLength, then byteLength raw bytes (no terminator;
//              embedded NULs are fine)
//   struct  := u32 byteLength, then each field's value, in reflect order
//   array   := u32 elementCount, u32 byteLength, then each element's value
//
// Enums with a name travel as their name (a string); see the limits below.
//
// Why these prefixes:
//  - Strings carry their byte length: that is all a reader needs to take
//    the bytes, and a character count would mean nothing for UTF-8.
//  - Arrays carry the element count because the dispatch asks for it
//    (arraySize()) before reading a single element, to size the vector.
//  - Structs and arrays also carry a byte length, which makes every
//    composite node a self-delimiting frame. The loader reads each node
//    from its own bounded sub-span, so (a) a node that doesn't consume
//    exactly its frame — schema drift, a corrupted inner prefix — is
//    caught at that node instead of silently shifting every later
//    field; (b) an element count larger than the frame's byte length is
//    rejected before the vector is resized, so a garbage count can't
//    trigger a multi-gigabyte allocation (every element encodes to at
//    least one byte, which the writer enforces too); and (c) a reader
//    can skip a node without understanding it. The cost is four bytes
//    per struct and per array, and the lazy writer knows every size
//    anyway, so no back-patching is needed.
//
// Keys are not stored. Both sides walk the same reflect() body, so the
// order is the schema; storing names would only repeat what both sides
// already know, and the dispatch drives loading in reflect order anyway,
// so the names couldn't be used to reorder. The price: no schema
// evolution. Adding, removing or reordering fields breaks old data —
// the frames catch most such mismatches, but e.g. swapping two int
// fields is undetectable. Use JSON where that matters.
//
// ---------------------------------------------------------------------
// How it maps onto the Reflector API
// ---------------------------------------------------------------------
// A Reflector is one slot. atKey / atIndex spawn a child reflector that
// the parent owns and that stays valid only until the parent's next
// atKey / atIndex (or the parent's destruction). The dispatch never says
// "this child is done", but that contract says it implicitly: the moment
// a parent spawns its next child, the previous one is complete.
//
// Saving (Writer) is therefore a stack of lazy nodes — the chain of live
// reflectors from the root down to the slot being visited. Each node
// buffers its own content and writes nothing into its parent. A node is
// folded into its parent (finish(): fold its own live child first, then
// the parent appends the size prefix plus the buffered bytes) when:
//  - its parent spawns the next sibling — atKey / atIndex begin with
//    foldChild(), or
//  - its parent itself finishes, which cascades the same way; the root
//    is finished explicitly by toBinary().
// So the unwind point is "the next spawn on the parent, or an explicit
// finish()": the very moment the parent destroys the child, just before
// it does so. A destructor would fire at the same point, but the fold
// can fail (a body past the u32 prefix range, an array of zero-byte
// elements), and a destructor must not throw; an explicit fold can
// report it, and a walk abandoned by an exception unwinds without
// writing anything. Each level's bytes are copied once into the level
// above.
//
// Loading (Reader) mirrors it: spawning a struct / array child reads the
// child's prefix from the parent's frame and hands the child exactly its
// sub-span; a primitive child reads straight from its parent's frame.
// When the parent spawns the next child (or finishes), the previous
// child must have consumed its frame exactly, or it throws.
//
// ---------------------------------------------------------------------
// Supported and rejected
// ---------------------------------------------------------------------
// Supported: bool, every integer width up to 64 bits, float, double,
// std::string, std::vector<T>, std::array<T, N>, Miro::Vector /
// Miro::Array, and reflected structs, nested arbitrarily.
//
// Rejected with a MiroBinary::Error (at the slot, before any of its
// bytes are written): maps, std::optional / OwningPointer, Omittable,
// raw JSON, polymorphic types (requirePolymorphicSupport), internally
// tagged unions (detected as a second object reflected into one slot),
// long double, null, schema walks. Every truncated read and every
// inconsistent prefix throws on load too.
//
// Limits: enums. A name-valued enum saves fine, but the enum loader asks
// the slot's kind() first, and a format with no type information can't
// answer — so loading any enum throws. The saving side has no signal
// that a string or integer came from an enum, so it can't reject it
// early.
//
// fromBinary throws on bad input (unlike fromJSON, which never throws);
// the target may then hold a partially loaded value.

#include <Miro/Reflect.h>

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace MiroBinary
{

using Bytes = std::vector<std::uint8_t>;
using ByteView = std::span<const std::uint8_t>;

class Error : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

namespace Encoding
{

template <typename T>
using BitsOf = std::conditional_t<sizeof(T) == 4, std::uint32_t, std::uint64_t>;

template <std::unsigned_integral U>
void appendLE(Bytes& out, U value)
{
    for (auto i = std::size_t {0}; i < sizeof(U); ++i)
        out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}

inline std::uint32_t checkedSize(std::size_t size, std::string_view what)
{
    if (size > std::numeric_limits<std::uint32_t>::max())
        throw Error("Binary: " + std::string(what)
                    + " is too large for its u32 size prefix");

    return static_cast<std::uint32_t>(size);
}

// A bounded read position over a span; every read is checked.
class Cursor
{
public:
    Cursor() = default;

    explicit Cursor(ByteView bytesToUse)
        : bytes(bytesToUse)
    {
    }

    std::size_t remaining() const { return bytes.size() - pos; }

    ByteView take(std::size_t count, std::string_view what)
    {
        if (count > remaining())
            throw Error("Binary: truncated input: " + std::string(what) + " needs "
                        + std::to_string(count) + " bytes, "
                        + std::to_string(remaining()) + " left");

        auto view = bytes.subspan(pos, count);
        pos += count;
        return view;
    }

    template <std::unsigned_integral U>
    U readLE(std::string_view what)
    {
        auto view = take(sizeof(U), what);
        auto value = U {};

        for (auto i = std::size_t {0}; i < sizeof(U); ++i)
            value |= static_cast<U>(static_cast<U>(view[i]) << (8 * i));

        return value;
    }

private:
    ByteView bytes;
    std::size_t pos = 0;
};

// memcpy rather than a cast: `storage` may be a `long` read as int32_t.
template <typename T>
void appendStored(Bytes& out, const void* storage)
{
    auto value = T {};
    std::memcpy(&value, storage, sizeof(T));

    if constexpr (std::is_floating_point_v<T>)
        appendLE(out, std::bit_cast<BitsOf<T>>(value));
    else
        appendLE(out, static_cast<std::make_unsigned_t<T>>(value));
}

template <typename T>
void loadStored(Cursor& in, void* storage, std::string_view what)
{
    auto value = T {};

    if constexpr (std::is_floating_point_v<T>)
        value = std::bit_cast<T>(in.readLE<BitsOf<T>>(what));
    else
        value = static_cast<T>(in.readLE<std::make_unsigned_t<T>>(what));

    std::memcpy(storage, &value, sizeof(T));
}

[[noreturn]] inline void rejectLongDouble()
{
    throw Error("Binary: long double has no portable fixed-width encoding");
}

// Works on PrimitiveRef::storage / storageType, so a float or a narrow
// integer is written at its own width, not the widened copy's.
inline void appendPrimitive(Bytes& out, const Miro::PrimitiveRef& ref)
{
    using Miro::StorageType;

    switch (ref.storageType)
    {
        case StorageType::Bool:
            out.push_back(*static_cast<const bool*>(ref.storage) ? 1 : 0);
            return;
        case StorageType::Int8:
            return appendStored<std::int8_t>(out, ref.storage);
        case StorageType::Int16:
            return appendStored<std::int16_t>(out, ref.storage);
        case StorageType::Int32:
            return appendStored<std::int32_t>(out, ref.storage);
        case StorageType::Int64:
            return appendStored<std::int64_t>(out, ref.storage);
        case StorageType::UInt8:
            return appendStored<std::uint8_t>(out, ref.storage);
        case StorageType::UInt16:
            return appendStored<std::uint16_t>(out, ref.storage);
        case StorageType::UInt32:
            return appendStored<std::uint32_t>(out, ref.storage);
        case StorageType::UInt64:
            return appendStored<std::uint64_t>(out, ref.storage);
        case StorageType::Float:
            return appendStored<float>(out, ref.storage);
        case StorageType::Double:
            return appendStored<double>(out, ref.storage);
        case StorageType::LongDouble:
            rejectLongDouble();
        case StorageType::String:
        {
            const auto& text = *static_cast<const std::string*>(ref.storage);
            appendLE(out, checkedSize(text.size(), "a string"));
            out.insert(out.end(), text.begin(), text.end());
            return;
        }
    }

    throw Error("Binary: unknown primitive storage type");
}

// Writes through `storage`; the dispatch keeps that write because the
// widened copy in `data` is left unchanged.
inline void loadPrimitive(Cursor& in, const Miro::PrimitiveRef& ref)
{
    using Miro::StorageType;

    switch (ref.storageType)
    {
        case StorageType::Bool:
        {
            auto byte = in.readLE<std::uint8_t>("a bool");

            if (byte > 1)
                throw Error("Binary: corrupt bool byte " + std::to_string(byte));

            *static_cast<bool*>(ref.storage) = byte == 1;
            return;
        }
        case StorageType::Int8:
            return loadStored<std::int8_t>(in, ref.storage, "an int8");
        case StorageType::Int16:
            return loadStored<std::int16_t>(in, ref.storage, "an int16");
        case StorageType::Int32:
            return loadStored<std::int32_t>(in, ref.storage, "an int32");
        case StorageType::Int64:
            return loadStored<std::int64_t>(in, ref.storage, "an int64");
        case StorageType::UInt8:
            return loadStored<std::uint8_t>(in, ref.storage, "a uint8");
        case StorageType::UInt16:
            return loadStored<std::uint16_t>(in, ref.storage, "a uint16");
        case StorageType::UInt32:
            return loadStored<std::uint32_t>(in, ref.storage, "a uint32");
        case StorageType::UInt64:
            return loadStored<std::uint64_t>(in, ref.storage, "a uint64");
        case StorageType::Float:
            return loadStored<float>(in, ref.storage, "a float");
        case StorageType::Double:
            return loadStored<double>(in, ref.storage, "a double");
        case StorageType::LongDouble:
            rejectLongDouble();
        case StorageType::String:
        {
            auto size = in.readLE<std::uint32_t>("a string's length prefix");
            auto text = in.take(size, "a string's bytes");
            static_cast<std::string*>(ref.storage)
                ->assign(reinterpret_cast<const char*>(text.data()), text.size());
            return;
        }
    }

    throw Error("Binary: unknown primitive storage type");
}

inline std::string slotName(std::string_view key)
{
    return "field '" + std::string(key) + "'";
}

inline std::string slotName(std::size_t index)
{
    return "element [" + std::to_string(index) + "]";
}

// Rejects, by the child's Options, every slot kind the format can't
// carry — before the child exists, so nothing of it is ever written.
template <typename Where>
void requireSupported(const Miro::Options& opts, const Where& where)
{
    auto fail = [&](std::string_view what)
    {
        throw Error("Binary: " + slotName(where) + " is " + std::string(what)
                    + ", which the binary format does not support");
    };

    if (opts.schema)
        fail("part of a schema walk");

    if (opts.omittable)
        fail("Miro::Omittable");

    if (opts.nullable)
        fail("nullable (std::optional or OwningPointer)");

    if (opts.shape == Miro::Shape::Map)
        fail("a map");

    if (opts.shape == Miro::Shape::Raw)
        fail("raw JSON");
}

[[noreturn]] inline void rejectPolymorphic(std::string_view context)
{
    throw Error("Binary: polymorphic types are not supported ("
                + std::string(context) + ")");
}

// The dispatch hands each reflectable object to its own slot exactly
// once. A second object in the same slot is an internally tagged union
// (reflectTagged reflects the alternative into its parent's slot and
// writes the tag after it, an order a positional loader can't mirror).
inline void requireFirstObject(bool& seen)
{
    if (seen)
        throw Error("Binary: two objects were reflected into one slot (an "
                    "internally tagged union?), which the binary format "
                    "does not support");

    seen = true;
}

} // namespace Encoding

// The saving reflector: one lazy node of the stack described above.
class Writer final : public Miro::Reflector
{
public:
    explicit Writer(Miro::Options optsToUse)
        : Reflector(optsToUse)
    {
    }

    void visit(Miro::PrimitiveRef ref) override
    {
        if (shape() != Miro::Shape::Primitive)
            throw Error("Binary: a primitive was written into a struct or "
                        "array slot");

        if (written)
            throw Error("Binary: a primitive slot was written twice");

        written = true;
        Encoding::appendPrimitive(body, ref);
    }

    void writeNull() override
    {
        throw Error("Binary: null is not supported by the binary format");
    }

    Miro::ValueKind kind() const override { return Miro::ValueKind::Absent; }

    Reflector& atKey(std::string_view key, Miro::Options childOpts) override
    {
        if (shape() != Miro::Shape::Object)
            throw Error("Binary: " + Encoding::slotName(key)
                        + " was reflected into a slot that is not a struct");

        return spawn(key, childOpts);
    }

    Reflector& atIndex(std::size_t index, Miro::Options childOpts) override
    {
        if (shape() != Miro::Shape::Array)
            throw Error("Binary: " + Encoding::slotName(index)
                        + " was reflected into a slot that is not an array");

        return spawn(index, childOpts);
    }

    bool visitObject(const Miro::ObjectView& /*object*/) override
    {
        Encoding::requireFirstObject(objectSeen);
        return false;
    }

    void requirePolymorphicSupport(std::string_view context) override
    {
        Encoding::rejectPolymorphic(context);
    }

    // The unwind step for this node: folds the live child (and, through
    // it, the whole live chain below), after which `body` is final.
    const Bytes& finish()
    {
        foldChild();
        return body;
    }

    // finish() for the root, handing over its bytes.
    Bytes takeBytes()
    {
        foldChild();
        return std::move(body);
    }

private:
    template <typename Where>
    Reflector& spawn(const Where& where, Miro::Options childOpts)
    {
        foldChild();
        Encoding::requireSupported(childOpts, where);
        child = std::make_unique<Writer>(childOpts);
        return *child;
    }

    // Appends the finished child, prefix first. A primitive's bytes
    // already carry whatever prefix they need (a string's length).
    void foldChild()
    {
        if (child == nullptr)
            return;

        const auto& childBody = child->finish();

        switch (child->shape())
        {
            case Miro::Shape::Primitive:
                break;

            case Miro::Shape::Object:
                Encoding::appendLE(
                    body, Encoding::checkedSize(childBody.size(), "a struct"));
                break;

            case Miro::Shape::Array:
                // The loader rejects count > byteLength as corrupt, so
                // never produce it.
                if (child->elements > childBody.size())
                    throw Error("Binary: array elements must each encode to "
                                "at least one byte");

                Encoding::appendLE(
                    body, Encoding::checkedSize(child->elements, "an array"));
                Encoding::appendLE(
                    body, Encoding::checkedSize(childBody.size(), "an array"));
                break;

            // Rejected when the child was spawned; never reached.
            case Miro::Shape::Map:
            case Miro::Shape::Raw:
                throw Error("Binary: unsupported slot shape");
        }

        body.insert(body.end(), childBody.begin(), childBody.end());
        ++elements;
        child.reset();
    }

    Bytes body;
    std::unique_ptr<Writer> child;

    // Children folded so far: the element count, for an array.
    std::size_t elements = 0;
    bool written = false;
    bool objectSeen = false;
};

// The loading reflector: the mirror of Writer.
class Reader final : public Miro::Reflector
{
public:
    // The root: reads the whole of `bytes` as its frame.
    Reader(ByteView bytes, Miro::Options optsToUse)
        : Reflector(optsToUse)
        , frame(bytes)
        , source(&frame)
    {
    }

    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;

    void visit(Miro::PrimitiveRef ref) override
    {
        if (shape() != Miro::Shape::Primitive)
            throw Error("Binary: a primitive was read from a struct or array "
                        "slot");

        if (read)
            throw Error("Binary: a primitive slot was read twice");

        read = true;
        Encoding::loadPrimitive(*source, ref);
    }

    void writeNull() override
    {
        throw Error("Binary: null is not supported by the binary format");
    }

    Miro::ValueKind kind() const override
    {
        if (shape() == Miro::Shape::Object)
            return Miro::ValueKind::Object;

        if (shape() == Miro::Shape::Array)
            return Miro::ValueKind::Array;

        throw Error("Binary: a primitive's kind was queried on load (an enum "
                    "or a tagged union?), but the binary format stores no "
                    "type information");
    }

    Reflector& atKey(std::string_view key, Miro::Options childOpts) override
    {
        if (shape() != Miro::Shape::Object)
            throw Error("Binary: " + Encoding::slotName(key)
                        + " was read from a slot that is not a struct");

        return spawn(key, childOpts);
    }

    Reflector& atIndex(std::size_t index, Miro::Options childOpts) override
    {
        if (shape() != Miro::Shape::Array)
            throw Error("Binary: " + Encoding::slotName(index)
                        + " was read from a slot that is not an array");

        if (index >= count)
            throw Error("Binary: " + Encoding::slotName(index)
                        + " is past the stored element count");

        return spawn(index, childOpts);
    }

    std::size_t arraySize() const override { return count; }

    bool visitObject(const Miro::ObjectView& /*object*/) override
    {
        Encoding::requireFirstObject(objectSeen);
        return false;
    }

    void requirePolymorphicSupport(std::string_view context) override
    {
        Encoding::rejectPolymorphic(context);
    }

    // The mirror of Writer::finish(): the live child, then this node,
    // must have consumed their frames exactly.
    void finish()
    {
        finishChild();

        if (shape() != Miro::Shape::Primitive && frame.remaining() != 0)
            throw Error("Binary: " + std::to_string(frame.remaining())
                        + " unread bytes left in a struct or array frame; the "
                          "data does not match the type");
    }

private:
    // A primitive child: reads straight from its parent's frame.
    Reader(Encoding::Cursor& parentFrame, Miro::Options optsToUse)
        : Reflector(optsToUse)
        , source(&parentFrame)
    {
    }

    // A struct or array child: owns exactly its sub-span.
    Reader(ByteView frameBytes, std::size_t countToUse, Miro::Options optsToUse)
        : Reflector(optsToUse)
        , frame(frameBytes)
        , source(&frame)
        , count(countToUse)
    {
    }

    template <typename Where>
    Reflector& spawn(const Where& where, Miro::Options childOpts)
    {
        finishChild();
        Encoding::requireSupported(childOpts, where);

        switch (childOpts.shape)
        {
            case Miro::Shape::Primitive:
                child.reset(new Reader(frame, childOpts));
                break;

            case Miro::Shape::Object:
            {
                auto size = frame.readLE<std::uint32_t>("a struct's size prefix");
                auto bytes = frame.take(size, "a struct's body");
                child.reset(new Reader(bytes, 0, childOpts));
                break;
            }

            case Miro::Shape::Array:
            {
                auto elementCount =
                    frame.readLE<std::uint32_t>("an array's element count");
                auto size = frame.readLE<std::uint32_t>("an array's size prefix");

                if (elementCount > size)
                    throw Error("Binary: corrupt array prefix: "
                                + std::to_string(elementCount) + " elements in "
                                + std::to_string(size) + " bytes");

                auto bytes = frame.take(size, "an array's body");
                child.reset(new Reader(bytes, elementCount, childOpts));
                break;
            }

            // Rejected by requireSupported above; never reached.
            case Miro::Shape::Map:
            case Miro::Shape::Raw:
                throw Error("Binary: unsupported slot shape");
        }

        return *child;
    }

    void finishChild()
    {
        if (child == nullptr)
            return;

        child->finish();
        child.reset();
    }

    Encoding::Cursor frame;

    // Where visit() reads: this node's frame, or the parent's for a
    // primitive slot.
    Encoding::Cursor* source = nullptr;
    std::unique_ptr<Reader> child;
    std::size_t count = 0;
    bool read = false;
    bool objectSeen = false;
};

// The root slot of a walk is a one-field struct envelope: reflecting
// the value as its field lets the public Property dispatch work out the
// value's shape, so nothing here reaches into Miro::Detail. The envelope
// adds no bytes of its own.
inline Miro::Options envelopeOptions(Miro::Mode mode)
{
    auto opts = Miro::Options {};
    opts.mode = mode;
    opts.shape = Miro::Shape::Object;
    return opts;
}

template <typename T>
Bytes toBinary(const T& value)
{
    auto root = Writer {envelopeOptions(Miro::Mode::Save)};
    root["value"](const_cast<T&>(value));
    return root.takeBytes();
}

// Throws MiroBinary::Error on truncated, corrupt or mismatched input.
template <typename T>
void fromBinary(T& value, ByteView bytes)
{
    auto root = Reader {bytes, envelopeOptions(Miro::Mode::Load)};
    root["value"](value);
    root.finish();
}

template <typename T>
T createFromBinary(ByteView bytes)
{
    auto value = T {};
    fromBinary(value, bytes);
    return value;
}

} // namespace MiroBinary

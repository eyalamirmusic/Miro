// A binary reflector built purely in user land (BinaryReflector.h),
// against the public Reflector interface only.

#include "BinaryReflector.h"

#include <Miro/Reflect.h>
#include <NanoTest/NanoTest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace nano;
using MiroBinary::Bytes;

namespace
{

struct Integers
{
    MIRO_REFLECT(i8, i16, i32, i64, u8, u16, u32, u64, plain, lng)

    std::int8_t i8 = 0;
    std::int16_t i16 = 0;
    std::int32_t i32 = 0;
    std::int64_t i64 = 0;
    std::uint8_t u8 = 0;
    std::uint16_t u16 = 0;
    std::uint32_t u32 = 0;
    std::uint64_t u64 = 0;
    int plain = 0;
    long lng = 0;
};

struct Floats
{
    MIRO_REFLECT(single, values)

    float single = 0.f;
    std::vector<double> values;
};

struct Point
{
    MIRO_REFLECT(x, y, label)

    int x = 0;
    int y = 0;
    std::string label;
};

struct Containers
{
    MIRO_REFLECT(flags, names, empty, points, grid, words, fixed)

    std::array<bool, 3> flags {};
    std::vector<std::string> names;
    std::vector<int> empty;
    std::vector<Point> points;
    std::vector<std::vector<int>> grid;
    std::vector<std::vector<std::string>> words;
    std::array<Point, 2> fixed {};
};

struct Leaf
{
    MIRO_REFLECT(name, values)

    std::string name;
    std::vector<int> values;
};

struct Branch
{
    MIRO_REFLECT(leaf, leaves, depth)

    Leaf leaf;
    std::vector<Leaf> leaves;
    int depth = 0;
};

struct Trunk
{
    MIRO_REFLECT(branch, branches, tag)

    Branch branch;
    std::vector<Branch> branches;
    std::string tag;
};

struct Root
{
    MIRO_REFLECT(trunk, trunks, done)

    Trunk trunk;
    std::vector<std::vector<Trunk>> trunks;
    bool done = false;
};

struct Small
{
    MIRO_REFLECT(id, name, data, on)

    std::int16_t id = -2;
    std::string name = "ab";
    std::vector<std::uint8_t> data {7, 8};
    bool on = true;
};

struct WithMap
{
    MIRO_REFLECT(before, table)

    int before = 1;
    std::map<std::string, int> table {{"a", 1}};
};

struct WithOptional
{
    MIRO_REFLECT(maybe)

    std::optional<int> maybe = 3;
};

struct WithOptionalInVector
{
    MIRO_REFLECT(items)

    std::vector<std::optional<int>> items {1};
};

struct WithOmittable
{
    MIRO_REFLECT(gone)

    Miro::Omittable<int> gone;
};

struct WithRawJson
{
    MIRO_REFLECT(raw)

    Miro::JSON raw;
};

enum class Colour
{
    red,
    green
};

struct WithEnum
{
    MIRO_REFLECT(colour)

    Colour colour = Colour::green;
};

template <typename T>
T roundTrip(const T& value)
{
    return MiroBinary::createFromBinary<T>(MiroBinary::toBinary(value));
}

// The error message when `body` throws MiroBinary::Error, else "".
template <typename F>
std::string binaryErrorOf(F&& body)
{
    try
    {
        body();
    }
    catch (const MiroBinary::Error& error)
    {
        return error.what();
    }

    return {};
}

bool contains(const std::string& text, std::string_view part)
{
    return text.find(part) != std::string::npos;
}

bool samePoint(const Point& lhs, const Point& rhs)
{
    return lhs.x == rhs.x && lhs.y == rhs.y && lhs.label == rhs.label;
}

Root makeRoot()
{
    auto leaf = Leaf {"leaf", {1, 2, 3}};
    auto branch = Branch {leaf, {leaf, Leaf {"", {}}}, 2};
    auto trunk = Trunk {branch, {branch, Branch {}}, "trunk"};

    auto root = Root {};
    root.trunk = trunk;
    root.trunks = {{trunk}, {}, {trunk, Trunk {}}};
    root.done = true;
    return root;
}

bool sameLeaf(const Leaf& lhs, const Leaf& rhs)
{
    return lhs.name == rhs.name && lhs.values == rhs.values;
}

bool sameBranch(const Branch& lhs, const Branch& rhs)
{
    if (!sameLeaf(lhs.leaf, rhs.leaf) || lhs.depth != rhs.depth
        || lhs.leaves.size() != rhs.leaves.size())
        return false;

    for (auto i = std::size_t {0}; i < lhs.leaves.size(); ++i)
        if (!sameLeaf(lhs.leaves[i], rhs.leaves[i]))
            return false;

    return true;
}

bool sameTrunk(const Trunk& lhs, const Trunk& rhs)
{
    if (!sameBranch(lhs.branch, rhs.branch) || lhs.tag != rhs.tag
        || lhs.branches.size() != rhs.branches.size())
        return false;

    for (auto i = std::size_t {0}; i < lhs.branches.size(); ++i)
        if (!sameBranch(lhs.branches[i], rhs.branches[i]))
            return false;

    return true;
}

} // namespace

auto binaryIntegers = test("Binary: every integer width round-trips") = []
{
    auto value = Integers {};
    value.i8 = std::numeric_limits<std::int8_t>::min();
    value.i16 = -12345;
    value.i32 = std::numeric_limits<std::int32_t>::min();
    value.i64 = std::numeric_limits<std::int64_t>::min();
    value.u8 = 255;
    value.u16 = 65535;
    value.u32 = std::numeric_limits<std::uint32_t>::max();
    value.u64 = std::numeric_limits<std::uint64_t>::max();
    value.plain = -1;
    value.lng = -7;

    auto copy = roundTrip(value);

    check(copy.i8 == value.i8);
    check(copy.i16 == value.i16);
    check(copy.i32 == value.i32);
    check(copy.i64 == value.i64);
    check(copy.u8 == value.u8);
    check(copy.u16 == value.u16);
    check(copy.u32 == value.u32);
    check(copy.u64 == value.u64);
    check(copy.plain == value.plain);
    check(copy.lng == value.lng);

    // Each field at its own width: 1+2+4+8 + 1+2+4+8 + 4 + sizeof(long),
    // plus the struct's u32 frame.
    auto expectedSize = 4 + 30 + 4 + sizeof(long);
    check(MiroBinary::toBinary(value).size() == expectedSize);
};

auto binaryHugeIntegers = test("Binary: integers past 2^53 are exact") = []
{
    auto value = Integers {};
    value.i64 = (std::int64_t {1} << 53) + 1;
    value.u64 = (std::uint64_t {1} << 63) + 3;

    auto copy = roundTrip(value);
    check(copy.i64 == value.i64);
    check(copy.u64 == value.u64);

    auto top = std::numeric_limits<std::int64_t>::max();
    check(roundTrip(top) == top);
};

auto binaryDoubles = test("Binary: double edge values survive bit for bit") = []
{
    auto value = Floats {};
    value.single = -1.5f;
    value.values = {std::numeric_limits<double>::quiet_NaN(),
                    std::numeric_limits<double>::infinity(),
                    -std::numeric_limits<double>::infinity(),
                    -0.0,
                    std::numeric_limits<double>::denorm_min(),
                    std::numeric_limits<double>::max(),
                    9007199254740993.0,
                    0.1};

    auto copy = roundTrip(value);

    check(copy.single == -1.5f);
    check(copy.values.size() == value.values.size());

    for (auto i = std::size_t {0}; i < value.values.size(); ++i)
        check(std::bit_cast<std::uint64_t>(copy.values[i])
              == std::bit_cast<std::uint64_t>(value.values[i]));

    check(std::isnan(copy.values[0]));
    check(std::signbit(copy.values[3]));
};

auto binaryBoolsAndStrings = test("Binary: bools and strings round-trip") = []
{
    check(roundTrip(true));
    check(!roundTrip(false));
    check(roundTrip(std::string {}).empty());
    check(roundTrip(std::string {"hello"}) == "hello");

    auto withNuls = std::string {"a\0b\0\0c", 6};
    auto copy = roundTrip(withNuls);
    check(copy.size() == 6);
    check(copy == withNuls);
};

auto binaryContainers = test("Binary: vectors, arrays and nesting round-trip") = []
{
    auto value = Containers {};
    value.flags = {true, false, true};
    value.names = {"", "one", std::string {"t\0o", 3}};
    value.points = {{1, 2, "a"}, {-3, 4, ""}};
    value.grid = {{}, {1}, {2, 3, 4}};
    value.words = {{"x", ""}, {}, {"yz"}};
    value.fixed = {Point {5, 6, "f"}, Point {7, 8, "g"}};

    auto copy = roundTrip(value);

    check(copy.flags == value.flags);
    check(copy.names == value.names);
    check(copy.empty.empty());
    check(copy.points.size() == 2);
    check(samePoint(copy.points[0], value.points[0]));
    check(samePoint(copy.points[1], value.points[1]));
    check(copy.grid == value.grid);
    check(copy.words == value.words);
    check(samePoint(copy.fixed[0], value.fixed[0]));
    check(samePoint(copy.fixed[1], value.fixed[1]));
};

auto binaryTopLevelVector = test("Binary: a top-level vector of vectors") = []
{
    auto value = std::vector<std::vector<std::string>> {{"a"}, {}, {"b", "c"}};
    check(roundTrip(value) == value);
    check(roundTrip(std::vector<int> {}).empty());
};

auto binaryDeepNesting = test("Binary: deeply nested structs round-trip") = []
{
    auto value = makeRoot();
    auto copy = roundTrip(value);

    check(copy.done);
    check(sameTrunk(copy.trunk, value.trunk));
    check(copy.trunks.size() == 3);
    check(copy.trunks[0].size() == 1);
    check(copy.trunks[1].empty());
    check(copy.trunks[2].size() == 2);
    check(sameTrunk(copy.trunks[0][0], value.trunks[0][0]));
    check(sameTrunk(copy.trunks[2][1], value.trunks[2][1]));
};

auto binaryGolden = test("Binary: golden bytes pin the format") = []
{
    // clang-format off
    auto expected = Bytes {
        0x13, 0x00, 0x00, 0x00,             // struct Small: 19 bytes
        0xFE, 0xFF,                         // id: int16 -2
        0x02, 0x00, 0x00, 0x00, 'a', 'b',   // name: u32 length, bytes
        0x02, 0x00, 0x00, 0x00,             // data: 2 elements
        0x02, 0x00, 0x00, 0x00,             //       in 2 bytes
        0x07, 0x08,                         //       uint8 7, 8
        0x01,                               // on: true
    };
    // clang-format on

    check(MiroBinary::toBinary(Small {}) == expected);

    auto loaded = MiroBinary::createFromBinary<Small>(expected);
    check(loaded.id == -2);
    check(loaded.name == "ab");
    check(loaded.data == std::vector<std::uint8_t> {7, 8});
    check(loaded.on);
};

auto binaryTruncated = test("Binary: every truncation of the input throws") = []
{
    auto bytes = MiroBinary::toBinary(makeRoot());

    for (auto size = std::size_t {0}; size < bytes.size(); ++size)
    {
        auto cut = MiroBinary::ByteView {bytes.data(), size};
        auto message =
            binaryErrorOf([&] { MiroBinary::createFromBinary<Root>(cut); });
        check(!message.empty());
    }
};

auto binaryCorrupt = test("Binary: corrupt prefixes and trailing bytes throw") = []
{
    auto good = MiroBinary::toBinary(Small {});

    auto longString = good;
    longString[6] = 0xFF;
    check(contains(
        binaryErrorOf([&] { MiroBinary::createFromBinary<Small>(longString); }),
        "truncated"));

    auto shortString = good;
    shortString[6] = 0x01;
    check(!binaryErrorOf([&] { MiroBinary::createFromBinary<Small>(shortString); })
               .empty());

    auto hugeCount = good;
    hugeCount[15] = 0x7F;
    check(contains(
        binaryErrorOf([&] { MiroBinary::createFromBinary<Small>(hugeCount); }),
        "corrupt array prefix"));

    auto structLength = good;
    structLength[0] = 0x20;
    check(!binaryErrorOf([&] { MiroBinary::createFromBinary<Small>(structLength); })
               .empty());

    auto badBool = good;
    badBool.back() = 0x02;
    check(contains(
        binaryErrorOf([&] { MiroBinary::createFromBinary<Small>(badBool); }),
        "corrupt bool"));

    auto trailing = good;
    trailing.push_back(0x00);
    check(contains(
        binaryErrorOf([&] { MiroBinary::createFromBinary<Small>(trailing); }),
        "unread bytes"));

    // A frame that holds more than its type reads is a mismatch.
    auto asPoint = binaryErrorOf(
        [&]
        { MiroBinary::createFromBinary<Point>(MiroBinary::toBinary(Small {})); });
    check(!asPoint.empty());
};

auto binaryRejectsUnsupported =
    test("Binary: maps, optionals and friends throw a clear error on save") = []
{
    auto map = binaryErrorOf([] { MiroBinary::toBinary(WithMap {}); });
    check(contains(map, "field 'table' is a map"));

    auto optional = binaryErrorOf([] { MiroBinary::toBinary(WithOptional {}); });
    check(contains(optional, "field 'maybe' is nullable"));

    auto inVector =
        binaryErrorOf([] { MiroBinary::toBinary(WithOptionalInVector {}); });
    check(contains(inVector, "element [0] is nullable"));

    auto omittable = binaryErrorOf([] { MiroBinary::toBinary(WithOmittable {}); });
    check(contains(omittable, "Omittable"));

    auto raw = binaryErrorOf([] { MiroBinary::toBinary(WithRawJson {}); });
    check(contains(raw, "raw JSON"));

    auto topLevel =
        binaryErrorOf([] { MiroBinary::toBinary(std::optional<int> {1}); });
    check(contains(topLevel, "nullable"));

    // Loading the same types is refused the same way, before reading.
    auto loadMap = binaryErrorOf(
        []
        { MiroBinary::createFromBinary<WithMap>(Bytes {4, 0, 0, 0, 1, 0, 0, 0}); });
    check(contains(loadMap, "is a map"));
};

auto binaryEnumLoadThrows = test("Binary: loading an enum throws clearly") = []
{
    auto bytes = MiroBinary::toBinary(WithEnum {});
    auto message =
        binaryErrorOf([&] { MiroBinary::createFromBinary<WithEnum>(bytes); });
    check(contains(message, "no type information"));
};

auto binaryJsonUnaffected = test("Binary: the same struct still gives JSON") = []
{
    auto value = Small {};
    MiroBinary::toBinary(value);

    check(Miro::toJSONString(value)
          == R"({"data":[7,8],"id":-2,"name":"ab","on":true})");

    auto point = Point {1, -2, "p"};
    auto fromJson =
        Miro::createFromJSONString<Point>(Miro::toJSONString(roundTrip(point)));
    check(samePoint(fromJson, point));
};

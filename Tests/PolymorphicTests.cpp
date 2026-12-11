// Coverage for polymorphic reflection: std::variant<Ts...>,
// Miro::Polymorphic<Base, Derived...>, the reflectPolymorphic callback
// API, the MIRO_REFLECT_POLY / MIRO_REFLECT_EXTERNAL_POLY macros, and
// and the schema walk that describes every alternative for codegen.

#include "TestHelpers.h"

#include <Miro/Miro.h>
#include <NanoTest/NanoTest.h>

#include <array>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

using namespace nano;
using namespace Miro;

namespace
{

struct Circle
{
    double radius = 0.0;
    MIRO_REFLECT(radius)
};

struct Square
{
    double side = 0.0;
    MIRO_REFLECT(side)
};

struct Triangle
{
    double base = 0.0;
    double height = 0.0;
    MIRO_REFLECT(base, height)
};

// Base class for the OwningPointer<Base> / Polymorphic<...> tests. Needs
// a virtual destructor so dynamic_cast works and OwningPointer's delete
// is well-formed; an empty reflect() satisfies Detail::AbleToReflect
// (the dispatcher never calls it directly — alternatives are always
// reflected through their concrete derived reflect()).
struct ShapeBase
{
    virtual ~ShapeBase() = default;
    void reflect(Miro::Reflector&) {}
};

struct CircleShape : ShapeBase
{
    double radius = 0.0;
    MIRO_REFLECT(radius)
};

struct SquareShape : ShapeBase
{
    double side = 0.0;
    MIRO_REFLECT(side)
};

// Used by the "MIRO_REFLECT_POLY" intrusive-macro test.
struct PolyVariantField
{
    std::variant<Circle, Square> value;
    MIRO_REFLECT_POLY(value, Circle, "circle", Square, "square")
};

namespace Shapes
{
struct Circle
{
};
} // namespace Shapes

namespace Icons
{
struct Circle
{
};
} // namespace Icons

static_assert(Detail::areAllDistinct(std::array {1, 2, 3}));
static_assert(!Detail::areAllDistinct(std::array {1, 2, 1}));
static_assert(Detail::areAllDistinct(std::array<int, 0> {}));
static_assert(Detail::haveDistinctTypeNames<Circle, Square, Triangle>());
static_assert(!Detail::haveDistinctTypeNames<Shapes::Circle, Icons::Circle>());

} // namespace

// File-scope (not anonymous) so MIRO_REFLECT_EXTERNAL_POLY's generated
// reflect() in namespace Miro doesn't pick up internal linkage from an
// anonymous-namespace parameter type, which would trip -Wunused-function
// on this TU.
struct ExternalPolyType
{
    std::variant<Circle, Square> shape;
};

MIRO_REFLECT_EXTERNAL_POLY(
    ExternalPolyType, shape, Circle, "circle", Square, "square")

namespace
{

// Nested-field test: a normal struct that owns a polymorphic field
// alongside a regular one. Validates the externally-tagged shape
// nests correctly under a JSON key.
struct Drawing
{
    std::string name;
    Polymorphic<ShapeBase, CircleShape, SquareShape> shape {};

    MIRO_REFLECT(name, shape)
};

// Hand-written reflect() for the "unknown tag on load" test. Exposes
// the dispatcher's handled() result through a member so the test can
// observe it without a side channel.
struct PolyWithHandledFlag
{
    std::variant<Circle, Square> value;
    mutable bool lastLoadHandled = false;

    void reflect(Miro::Reflector& ref)
    {
        auto dispatcher =
            Miro::PolymorphicDispatcher<std::variant<Circle, Square>> {ref, value};
        dispatcher.template alt<Circle>("circle");
        dispatcher.template alt<Square>("square");
        lastLoadHandled = dispatcher.handled();
    }
};

struct ShapeHolder
{
    std::string label;
    std::variant<Circle, Square> shape;

    MIRO_REFLECT(label, shape)
};

struct CustomTaggedShape
{
    std::variant<Circle, Square> value;

    void reflect(Miro::Reflector& ref)
    {
        Miro::reflectPolymorphic(ref,
                                 value,
                                 [](auto& d)
                                 {
                                     d.template alt<Circle>("circle");
                                     d.template alt<Square>("square-shape");
                                 });
    }
};

struct OutlineLeaf
{
    std::string text;
    MIRO_REFLECT(text)
};

struct OutlineNode;

struct OutlineGroup
{
    std::vector<OutlineNode> children;
    MIRO_REFLECT(children)
};

struct OutlineNode
{
    std::variant<OutlineLeaf, OutlineGroup> content;
    MIRO_REFLECT(content)
};

struct PrimitiveChoice
{
    std::variant<int, std::string> value;
    MIRO_REFLECT(value)
};

struct RepeatedTagShape
{
    std::variant<Circle, Square> value;

    void reflect(Miro::Reflector& ref)
    {
        Miro::reflectPolymorphic(ref,
                                 value,
                                 [](auto& d)
                                 {
                                     d.template alt<Circle>("shape");
                                     d.template alt<Square>("shape");
                                 });
    }
};

struct ShapeCollection
{
    std::vector<std::variant<Circle, Square>> shapes;
    std::optional<std::variant<Circle, Square>> highlighted;

    MIRO_REFLECT(shapes, highlighted)
};

} // namespace

auto variantRoundTripCircle = test("variant<Circle, Square> round-trips Circle") = []
{
    auto original = std::variant<Circle, Square> {Circle {2.5}};
    auto json = toJSONString(original);

    check(json == R"({"Circle":{"radius":2.5}})");

    auto loaded = createFromJSONString<std::variant<Circle, Square>>(json);

    check(std::holds_alternative<Circle>(loaded));
    check(std::get<Circle>(loaded).radius == 2.5);
};

auto variantRoundTripSquare = test("variant<Circle, Square> round-trips Square") = []
{
    auto original = std::variant<Circle, Square> {Square {4.0}};
    auto json = toJSONString(original);

    check(json == R"({"Square":{"side":4}})");

    auto loaded = createFromJSONString<std::variant<Circle, Square>>(json);

    check(std::holds_alternative<Square>(loaded));
    check(std::get<Square>(loaded).side == 4.0);
};

auto variantOfPrimitiveCustomTags =
    test("variant of primitives with custom tags via reflectPolymorphic") = []
{
    struct Wrapper
    {
        std::variant<int, std::string> value;

        void reflect(Miro::Reflector& ref)
        {
            Miro::reflectPolymorphic(ref,
                                     value,
                                     [](auto& d)
                                     {
                                         d.template alt<int>("int");
                                         d.template alt<std::string>("string");
                                     });
        }
    };

    auto intHolder = Wrapper {.value = 42};
    auto intJson = toJSONString(intHolder);
    check(intJson == R"({"int":42})");
    auto intLoaded = createFromJSONString<Wrapper>(intJson);
    check(std::holds_alternative<int>(intLoaded.value));
    check(std::get<int>(intLoaded.value) == 42);

    auto stringHolder = Wrapper {.value = std::string {"hello"}};
    auto stringJson = toJSONString(stringHolder);
    check(stringJson == R"({"string":"hello"})");
    auto stringLoaded = createFromJSONString<Wrapper>(stringJson);
    check(std::holds_alternative<std::string>(stringLoaded.value));
    check(std::get<std::string>(stringLoaded.value) == "hello");
};

auto polymorphicHolderCircleRoundTrip =
    test("Polymorphic<ShapeBase, CircleShape, SquareShape> round-trips Circle") = []
{
    auto original = Polymorphic<ShapeBase, CircleShape, SquareShape> {};
    auto* derived = original.value.create<CircleShape>();
    derived->radius = 1.25;

    auto json = toJSONString(original);
    check(json == R"({"CircleShape":{"radius":1.25}})");

    auto loaded =
        createFromJSONString<Polymorphic<ShapeBase, CircleShape, SquareShape>>(json);

    check(loaded.value.get() != nullptr);
    auto* circle = dynamic_cast<CircleShape*>(loaded.value.get());
    check(circle != nullptr);
    check(circle->radius == 1.25);
};

auto polymorphicHolderSquareRoundTrip =
    test("Polymorphic<ShapeBase, CircleShape, SquareShape> round-trips Square") = []
{
    auto original = Polymorphic<ShapeBase, CircleShape, SquareShape> {};
    auto* derived = original.value.create<SquareShape>();
    derived->side = 7.5;

    auto json = toJSONString(original);
    check(json == R"({"SquareShape":{"side":7.5}})");

    auto loaded =
        createFromJSONString<Polymorphic<ShapeBase, CircleShape, SquareShape>>(json);

    check(loaded.value.get() != nullptr);
    auto* square = dynamic_cast<SquareShape*>(loaded.value.get());
    check(square != nullptr);
    check(square->side == 7.5);
};

auto reflectPolymorphicCustomTags =
    test("reflectPolymorphic with custom lowercase tags round-trips") = []
{
    struct LowerCaseTagged
    {
        std::variant<Circle, Square> value;

        void reflect(Miro::Reflector& ref)
        {
            Miro::reflectPolymorphic(ref,
                                     value,
                                     [](auto& d)
                                     {
                                         d.template alt<Circle>("circle");
                                         d.template alt<Square>("square");
                                     });
        }
    };

    auto holder = LowerCaseTagged {.value = Square {3.0}};
    auto json = toJSONString(holder);
    check(json == R"({"square":{"side":3}})");

    auto loaded = createFromJSONString<LowerCaseTagged>(json);
    check(std::holds_alternative<Square>(loaded.value));
    check(std::get<Square>(loaded.value).side == 3.0);
};

auto reflectPolyMacroRoundTrip =
    test("MIRO_REFLECT_POLY round-trips with lowercase tags") = []
{
    auto holder = PolyVariantField {.value = Circle {9.0}};
    auto json = toJSONString(holder);

    check(json == R"({"circle":{"radius":9}})");

    auto loaded = createFromJSONString<PolyVariantField>(json);
    check(std::holds_alternative<Circle>(loaded.value));
    check(std::get<Circle>(loaded.value).radius == 9.0);
};

auto reflectExternalPolyMacroRoundTrip =
    test("MIRO_REFLECT_EXTERNAL_POLY round-trips a non-intrusive type") = []
{
    auto holder = ExternalPolyType {.shape = Square {6.0}};
    auto json = toJSONString(holder);

    check(json == R"({"square":{"side":6}})");

    auto loaded = createFromJSONString<ExternalPolyType>(json);
    check(std::holds_alternative<Square>(loaded.shape));
    check(std::get<Square>(loaded.shape).side == 6.0);
};

auto unknownTagOnLoadLeavesValueAlone =
    test("unknown tag on load leaves value untouched and reports !handled") = []
{
    auto holder = PolyWithHandledFlag {.value = Circle {0.0}};

    // Save and confirm the round trip baseline works.
    auto json = toJSONString(holder);
    check(json == R"({"circle":{"radius":0}})");

    // Now load a payload carrying a tag we didn't register.
    fromJSONString(holder, R"({"triangle":{"base":1,"height":2}})");

    check(!holder.lastLoadHandled);
    // The variant should still hold a Circle (its prior state) — no
    // alternative matched, so assign<T>() never fired.
    check(std::holds_alternative<Circle>(holder.value));
};

auto nestedPolymorphicFieldRoundTrip =
    test("Polymorphic field nested in a regular struct round-trips") = []
{
    auto drawing = Drawing {.name = "first"};
    auto* derived = drawing.shape.value.create<CircleShape>();
    derived->radius = 11.0;

    auto json = toJSONString(drawing);
    check(json == R"({"name":"first","shape":{"CircleShape":{"radius":11}}})");

    auto loaded = createFromJSONString<Drawing>(json);
    check(loaded.name == "first");
    check(loaded.shape.value.get() != nullptr);
    auto* circle = dynamic_cast<CircleShape*>(loaded.shape.value.get());
    check(circle != nullptr);
    check(circle->radius == 11.0);
};

auto xmlVariantRoundTrip =
    test("variant nested in a named struct round-trips through XML") = []
{
    // Top-level XML uses the type's short name as the root element name,
    // which produces invalid XML for unnamed/templated types — so we
    // wrap the variant in a regular struct (the realistic use case).
    auto original = PolyVariantField {.value = Square {2.0}};
    auto xmlString = toXMLString(original);

    auto loaded = createFromXMLString<PolyVariantField>(xmlString);
    check(std::holds_alternative<Square>(loaded.value));
    check(std::get<Square>(loaded.value).side == 2.0);
};

auto variantFieldTypeScript =
    test("variant field: TypeScript emits a union of one-key objects") = []
{
    auto out = TypeScript::toTypes<ShapeHolder>();

    check(contains(out, "export interface Circle {"));
    check(contains(out, "shape: { Circle: Circle } | { Square: Square };"));
    check(
        comesBefore(out, "export interface Square", "export interface ShapeHolder"));
};

auto variantFieldZod =
    test("variant field: Zod emits a union of one-key objects") = []
{
    auto out = TypeScript::toZod<ShapeHolder>();

    check(contains(
        out,
        "shape: z.union([z.object({ Circle: Circle }), z.object({ Square: Square })]),"));
};

auto variantFieldJsonSchema =
    test("variant field: JSON Schema emits a oneOf of one-key objects") = []
{
    auto schema = schemaOf<ShapeHolder>();
    auto& arms = schema["$defs"]["ShapeHolder"]["properties"]["shape"]["oneOf"];

    check(arms.asArray().size() == 2);
    check(arms[0]["type"].asString() == "object");
    check(arms[0]["properties"]["Circle"]["$ref"].asString() == "#/$defs/Circle");
    check(arms[0]["required"][0].asString() == "Circle");
    check(arms[1]["properties"]["Square"]["$ref"].asString() == "#/$defs/Square");
    check(schema["$defs"]["Square"]["type"].asString() == "object");
};

auto variantFieldCppHeader =
    test("variant field: the C++ emitter renders a std::variant field") = []
{
    auto out = Cpp::toHeader<ShapeHolder>();

    check(contains(out, "std::variant<Circle, Square> shape;"));
    check(comesBefore(out, "struct Circle", "struct ShapeHolder"));
};

auto polymorphicHolderFieldTypeScript =
    test("Polymorphic field: TypeScript names each derived type as a tag") = []
{
    auto out = TypeScript::toTypes<Drawing>();

    check(contains(out, "name: string;"));
    check(contains(
        out, "shape: { CircleShape: CircleShape } | { SquareShape: SquareShape };"));
    check(contains(out, "export interface CircleShape {"));
};

auto customTagsTypeScript = test(
    "reflectPolymorphic custom tags: TypeScript quotes a non-identifier tag") = []
{
    auto out = TypeScript::toTypes<CustomTaggedShape>();

    check(contains(out,
                   "export type CustomTaggedShape = { circle: Circle } "
                   "| { \"square-shape\": Square };"));
};

auto customTagsZod =
    test("reflectPolymorphic custom tags: Zod quotes a non-identifier tag") = []
{
    auto out = TypeScript::toZod<CustomTaggedShape>();

    check(contains(out,
                   "export const CustomTaggedShape = z.union([z.object({ circle: "
                   "Circle }), z.object({ \"square-shape\": Square })]);"));
};

auto customTagsJsonSchema =
    test("reflectPolymorphic custom tags: JSON Schema keys each arm by its tag") = []
{
    auto schema = schemaOf<CustomTaggedShape>();
    auto& arm = schema["$defs"]["CustomTaggedShape"]["oneOf"][1];

    check(schema["$ref"].asString() == "#/$defs/CustomTaggedShape");
    check(arm["properties"]["square-shape"]["$ref"].asString() == "#/$defs/Square");
    check(arm["required"][0].asString() == "square-shape");
};

auto customTagsCppHeader = test(
    "reflectPolymorphic custom tags: the C++ emitter renders a variant alias") = []
{
    auto out = Cpp::toHeader<CustomTaggedShape>();

    check(contains(out, "using CustomTaggedShape = std::variant<Circle, Square>;"));
};

auto recursiveVariantTypeScript =
    test("recursive variant: the walk ends and refers back by name") = []
{
    auto out = TypeScript::toTypes<OutlineNode>();

    check(contains(out, "children: OutlineNode[];"));
    check(contains(out,
                   "content: { OutlineLeaf: OutlineLeaf } "
                   "| { OutlineGroup: OutlineGroup };"));
    check(comesBefore(
        out, "export interface OutlineGroup", "export interface OutlineNode"));
};

auto recursiveVariantJsonSchema =
    test("recursive variant: JSON Schema refers back through $defs") = []
{
    auto schema = schemaOf<OutlineNode>();
    auto& group = schema["$defs"]["OutlineGroup"];

    check(group["properties"]["children"]["items"]["$ref"].asString()
          == "#/$defs/OutlineNode");
    check(schema["$defs"]["OutlineNode"]["properties"]["content"]["oneOf"][1]
                ["properties"]["OutlineGroup"]["$ref"]
                    .asString()
          == "#/$defs/OutlineGroup");
};

// The default tag of std::string is whatever the compiler spells it
// ("basic_string<char>" on clang), so the tests ask typeNameOf for it.
namespace
{
std::string getStringAlternativeTag()
{
    return std::string {Detail::typeNameOf<std::string>()};
}
} // namespace

auto primitiveVariantTypeScript =
    test("variant of primitives: TypeScript keys each arm by the type name") = []
{
    auto out = TypeScript::toTypes<PrimitiveChoice>();

    // The key is bare or quoted depending on how the compiler spells the tag.
    check(contains(out, "value: { int: number } | { "));
    check(contains(out, getStringAlternativeTag()));
    check(contains(out, ": string };"));
};

auto primitiveVariantJsonSchema =
    test("variant of primitives: JSON Schema arms hold primitive schemas") = []
{
    auto schema = schemaOf<PrimitiveChoice>();
    auto& arms = schema["$defs"]["PrimitiveChoice"]["properties"]["value"]["oneOf"];

    check(arms[0]["properties"]["int"]["type"].asString() == "integer");
    check(arms[1]["properties"][getStringAlternativeTag()]["type"].asString()
          == "string");
};

auto vectorAndOptionalVariantTypeScript =
    test("vector and optional variants: TypeScript keeps the union grouped") = []
{
    auto out = TypeScript::toTypes<ShapeCollection>();

    check(contains(out, "shapes: ({ Circle: Circle } | { Square: Square })[];"));
    check(contains(out,
                   "highlighted?: { Circle: Circle } | { Square: Square } | null;"));
};

auto vectorAndOptionalVariantZod =
    test("vector and optional variants: Zod wraps the union") = []
{
    auto out = TypeScript::toZod<ShapeCollection>();

    check(contains(out,
                   "shapes: z.array(z.union([z.object({ Circle: Circle }), "
                   "z.object({ Square: Square })])),"));
    check(contains(out,
                   "highlighted: z.union([z.object({ Circle: Circle }), "
                   "z.object({ Square: Square })]).nullish(),"));
};

auto vectorAndOptionalVariantJsonSchema =
    test("vector and optional variants: JSON Schema nests the oneOf") = []
{
    auto schema = schemaOf<ShapeCollection>();
    auto& properties = schema["$defs"]["ShapeCollection"]["properties"];

    check(properties["shapes"]["items"]["oneOf"].asArray().size() == 2);
    check(properties["highlighted"]["oneOf"].asArray().size() == 2);
    check(properties["highlighted"]["nullable"].asBool());
};

auto vectorAndOptionalVariantCppHeader =
    test("vector and optional variants: the C++ emitter wraps the variant") = []
{
    auto out = Cpp::toHeader<ShapeCollection>();

    check(contains(out, "std::vector<std::variant<Circle, Square>> shapes;"));
    check(contains(out, "std::optional<std::variant<Circle, Square>> highlighted;"));
};

auto unsupportedReflectorThrowsOnPolymorphic = test(
    "variant: a reflector that can't describe unions throws in schema mode") = []
{
    // JsonReflector never calls beginPolymorphicAlternative in a normal
    // walk; forcing schema mode on it exercises the base-class guard.
    auto json = JSON {};
    auto ref = JsonReflector {
        json,
        Detail::topLevelOptions<std::variant<Circle, Square>>(Mode::Save,
                                                              /*schema=*/true)};
    auto value = std::variant<Circle, Square> {};

    auto threw = false;
    try
    {
        Detail::reflectValue(ref, value);
    }
    catch (const std::logic_error&)
    {
        threw = true;
    }

    check(threw);
};

auto repeatedPolymorphicTagThrowsOnExport =
    test("reflectPolymorphic: exporting a callback that repeats a tag throws") = []
{
    auto threw = false;
    try
    {
        (void) schemaOf<RepeatedTagShape>();
    }
    catch (const std::logic_error& error)
    {
        threw = contains(error.what(), "\"shape\"");
    }

    check(threw);
};

auto variantFieldStrictJsonSchema =
    test("variant field: the OpenAI strict schema closes each one-key arm") = []
{
    auto schema = schemaOf<ShapeHolder>(Schema::Dialect::openAiStrict());
    auto& arms = schema["$defs"]["ShapeHolder"]["properties"]["shape"]["anyOf"];

    check(arms.asArray().size() == 2);
    check(arms[0]["properties"]["Circle"]["$ref"].asString() == "#/$defs/Circle");
    check(arms[0]["required"][0].asString() == "Circle");
    check(!arms[0]["additionalProperties"].asBool());
};

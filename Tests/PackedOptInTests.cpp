#include <Miro/Reflect.h>

#include <NanoTest/NanoTest.h>

#include <cstddef>
#include <memory>
#include <string_view>
#include <variant>
#include <vector>

// This file declares no reflectValue overload, so it shows what Miro does
// on its own: a std::vector is walked even when the reflector could take
// it whole, and reflectPacked() is the call that offers it.

using namespace nano;
using namespace Miro;

namespace
{

struct BlockTakingLog
{
    std::size_t packedCalls = 0;
    std::size_t elementVisits = 0;
};

struct BlockTakingReflector : Reflector
{
    BlockTakingReflector(BlockTakingLog& logToUse, Options optsToUse)
        : Reflector(optsToUse)
        , log(logToUse)
    {
    }

    void visit(PrimitiveRef /*ref*/) override { ++log.elementVisits; }
    void writeNull() override {}
    ValueKind kind() const override { return ValueKind::Array; }

    VisitResult tryVisit(BlockRef block) override
    {
        if (std::get_if<PackedArrayRef>(&block.data) == nullptr)
            return VisitResult::declined;

        ++log.packedCalls;
        return VisitResult::handled;
    }

    Reflector& atKey(std::string_view /*key*/, Options childOpts) override
    {
        return createChild(childOpts);
    }

    Reflector& atIndex(std::size_t /*index*/, Options childOpts) override
    {
        return createChild(childOpts);
    }

    Reflector& createChild(const Options& childOpts)
    {
        child = std::make_unique<BlockTakingReflector>(log, childOpts);
        return *child;
    }

    BlockTakingLog& log;
    std::unique_ptr<BlockTakingReflector> child;
};

// Takes no blocks: it keeps the default tryVisit, which declines.
struct ElementOnlyReflector : Reflector
{
    ElementOnlyReflector(BlockTakingLog& logToUse, Options optsToUse)
        : Reflector(optsToUse)
        , log(logToUse)
    {
    }

    void visit(PrimitiveRef /*ref*/) override { ++log.elementVisits; }
    void writeNull() override {}
    ValueKind kind() const override { return ValueKind::Array; }

    Reflector& atKey(std::string_view /*key*/, Options childOpts) override
    {
        return createChild(childOpts);
    }

    Reflector& atIndex(std::size_t /*index*/, Options childOpts) override
    {
        return createChild(childOpts);
    }

    Reflector& createChild(const Options& childOpts)
    {
        child = std::make_unique<ElementOnlyReflector>(log, childOpts);
        return *child;
    }

    BlockTakingLog& log;
    std::unique_ptr<ElementOnlyReflector> child;
};

struct Samples
{
    MIRO_REFLECT(values)

    std::vector<float> values {1.0f, 2.0f, 3.0f};
};

auto vectorFieldIsWalkedByDefault = test(
    "Packed opt-in: Miro walks a std::vector even for a block-taking reflector") = []
{
    auto samples = Samples {};
    auto log = BlockTakingLog {};
    auto saveOptions = Detail::topLevelOptions<Samples>(Mode::Save);
    auto reflector = BlockTakingReflector {log, saveOptions};
    using Miro::Detail::reflectValue;
    reflectValue(reflector, samples);

    check(log.packedCalls == 0);
    check(log.elementVisits == samples.values.size());
};

auto reflectPackedOffersTheBlock =
    test("Packed opt-in: reflectPacked offers the vector in one call") = []
{
    auto values = std::vector<float> {1.0f, 2.0f, 3.0f};
    auto log = BlockTakingLog {};
    auto saveOptions = Detail::topLevelOptions<std::vector<float>>(Mode::Save);
    auto reflector = BlockTakingReflector {log, saveOptions};
    reflectPacked(reflector, values);

    check(log.packedCalls == 1);
    check(log.elementVisits == 0);
};

auto defaultTryVisitWalksElements = test(
    "Packed opt-in: a reflector that keeps the default tryVisit gets the walk") = []
{
    auto values = std::vector<float> {1.0f, 2.0f, 3.0f};
    auto log = BlockTakingLog {};
    auto saveOptions = Detail::topLevelOptions<std::vector<float>>(Mode::Save);
    auto reflector = ElementOnlyReflector {log, saveOptions};
    reflectPacked(reflector, values);

    check(log.elementVisits == values.size());
};

} // namespace

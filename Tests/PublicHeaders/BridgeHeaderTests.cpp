// Self-containment check: <Miro/Bridge.h> must compile as the first
// and only Miro include, and must supply the runtime bridge surface.

#include <Miro/Bridge.h>

#include <NanoTest/NanoTest.h>

using namespace nano;

// Bridge.h does not pull in Reflection/ReflectJson.h, so this pins that a raw
// JSON slot is Shape::Raw without it. A TU that classified it differently
// would emit a clashing childOptionsFor<Json::Value>.
static_assert(Miro::Detail::shapeOf<Miro::JSON>() == Miro::Shape::Raw);

auto bridgeEntryHeader = test("Entry header: Miro/Bridge.h is self-contained") = []
{
    auto bridge = Miro::Bridge {};
    bridge.on("answer", +[] { return 42; });

    check(bridge.dispatch("answer", Miro::JSON {}).asNumber() == 42.0);
};

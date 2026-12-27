#include <Miro/Json.h>
#include <NanoTest/NanoTest.h>

#include <string>
#include <string_view>

using namespace nano;

namespace
{

// The escaping rules spelled out one byte at a time, so the expected text
// owes nothing to how the printer finds its clean runs.
std::string expectedByte(char c)
{
    if (c == '"')
        return "\\\"";
    if (c == '\\')
        return "\\\\";
    if (c == '\b')
        return "\\b";
    if (c == '\f')
        return "\\f";
    if (c == '\n')
        return "\\n";
    if (c == '\r')
        return "\\r";
    if (c == '\t')
        return "\\t";

    auto byte = static_cast<unsigned char>(c);

    if (byte >= 0x20)
        return std::string(1, c);

    auto digits = std::string_view("0123456789abcdef");
    return std::string("\\u00") + digits[byte / 16u] + digits[byte % 16u];
}

std::string expectedString(const std::string& text)
{
    auto result = std::string("\"");

    for (auto c: text)
        result += expectedByte(c);

    return result + "\"";
}

bool printsAsExpected(const std::string& text)
{
    return Miro::Json::print(Miro::Json::Value(text)) == expectedString(text);
}

std::string cleanRun(std::size_t length)
{
    auto result = std::string();

    for (auto i = std::size_t {0}; i < length; ++i)
        result += static_cast<char>('a' + i % 26);

    return result;
}

const auto escapedBytes = std::string("\"\\\b\f\n\r\t\0\x01\x1F", 10);

auto singleBytes = test("Print string: every single byte") = []
{
    for (auto i = 0; i < 256; ++i)
    {
        auto text = std::string(1, static_cast<char>(i));

        check(printsAsExpected(text));
        check(printsAsExpected(cleanRun(20) + text + cleanRun(20)));
    }
};

auto literalBytes = test("Print string: escape spellings") = []
{
    auto text = std::string("\"\\/\b\f\n\r\t\0\x1F\x7F", 11);
    auto printed = Miro::Json::print(Miro::Json::Value(text));

    check(printed == "\"\\\"\\\\/\\b\\f\\n\\r\\t\\u0000\\u001f\x7F\"");
};

auto cleanRuns = test("Print string: clean runs") = []
{
    for (auto length = std::size_t {0}; length <= 70; ++length)
        check(printsAsExpected(cleanRun(length)));
};

// Position 0 and length - 1 are the escape as first and last byte.
auto escapePositions = test("Print string: an escape at every position") = []
{
    for (auto length = std::size_t {1}; length <= 71; ++length)
    {
        auto allMatch = true;

        for (auto position = std::size_t {0}; position < length; ++position)
        {
            for (auto escape: escapedBytes)
            {
                auto text = cleanRun(length);
                text[position] = escape;
                allMatch = allMatch && printsAsExpected(text);
            }
        }

        check(allMatch);
    }
};

auto consecutiveEscapes = test("Print string: consecutive escapes") = []
{
    check(printsAsExpected(escapedBytes));
    check(printsAsExpected(escapedBytes + escapedBytes));
    check(printsAsExpected(cleanRun(33) + escapedBytes + cleanRun(33)));
    check(printsAsExpected(std::string(70, '"')));
    check(printsAsExpected(std::string(70, '\0')));
};

auto embeddedNul = test("Print string: embedded NUL") = []
{
    auto text = std::string("ab\0cd", 5);

    check(Miro::Json::print(Miro::Json::Value(text)) == "\"ab\\u0000cd\"");
};

auto utf8 = test("Print string: UTF-8 goes out verbatim") = []
{
    // Two, three and four byte sequences: e acute, euro sign, an emoji.
    auto text = std::string("\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80");

    check(Miro::Json::print(Miro::Json::Value(text)) == "\"" + text + "\"");

    auto mixed = std::string();

    for (auto i = 0; i < 20; ++i)
        mixed += text + "\n";

    check(printsAsExpected(mixed));
};

auto invalidUtf8 = test("Print string: invalid UTF-8 goes out verbatim") = []
{
    auto text = std::string("\x80\xBF\xC3 \xE2\x82 \xFF\xFE");

    check(Miro::Json::print(Miro::Json::Value(text)) == "\"" + text + "\"");
};

auto objectKeys = test("Print string: object keys are escaped too") = []
{
    for (auto length = std::size_t {1}; length <= 16; ++length)
    {
        auto key = cleanRun(length) + "\n";
        auto object = Miro::Json::Object();
        object[key] = Miro::Json::Value(true);

        check(Miro::Json::print(Miro::Json::Value(object))
              == "{" + expectedString(key) + ":true}");
    }
};

} // namespace

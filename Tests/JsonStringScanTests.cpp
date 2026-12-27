#include <Miro/Json.h>
#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>

// Strings around the sizes where the parser and the printer switch from their
// inline loops (one byte, then eight at a time) to ESIMD and back for the tail,
// and around its 16 and 32 byte lanes, checked against a reference that looks
// at one byte at a time.

using namespace nano;

namespace
{

constexpr auto maxLength = std::size_t {200};

std::string filler(std::size_t length)
{
    // Includes bytes that differ from a break only in the top bit or two.
    // None of them makes a valid escape after a backslash, or is whitespace.
    auto pattern = std::string_view("ac!#[]\x7F\xA2\xDC\x80|z\xFF\x9F^~");
    auto result = std::string();

    for (auto i = std::size_t {0}; i < length; ++i)
        result += pattern[(i * 7 + i / 16) % pattern.size()];

    return result;
}

// What a parse gave: the string, or the error message (which holds the offset).
struct Outcome
{
    bool operator==(const Outcome&) const = default;

    std::string text;
    std::string error;
};

Outcome failure(std::size_t position, const std::string& message)
{
    return {{},
            "JSON parse error at position " + std::to_string(position) + ": "
                + message};
}

// Knows only the escapes \n and \": any other one is an error.
Outcome referenceParse(std::string_view input)
{
    auto text = std::string();
    auto i = std::size_t {1};

    while (i < input.size())
    {
        auto c = input[i++];

        if (c == '"')
        {
            if (i == input.size())
                return {text, {}};

            return failure(i, "unexpected trailing content");
        }

        if (c != '\\')
        {
            text += c;
            continue;
        }

        if (i == input.size())
            return failure(i, "unexpected end of string escape");

        auto escaped = input[i++];

        if (escaped == 'n')
            text += '\n';
        else if (escaped == '"')
            text += '"';
        else
            return failure(
                i, "invalid escape character '" + std::string(1, escaped) + "'");
    }

    return failure(i, "expected '\"' but reached end of input");
}

Outcome actualParse(std::string_view input)
{
    try
    {
        return {Miro::Json::parse(input).asString(), {}};
    }
    catch (const Miro::Json::ParseError& error)
    {
        return {{}, error.what()};
    }
}

// Parses input at the given offset from an aligned address, in a buffer that
// ends right behind it, so a sanitizer sees any read past the end.
bool parsesAsReference(std::string_view input, std::size_t alignment = 0)
{
    auto buffer = std::make_unique<char[]>(alignment + input.size());
    std::copy(input.begin(), input.end(), buffer.get() + alignment);
    auto view = std::string_view(buffer.get() + alignment, input.size());

    return actualParse(view) == referenceParse(input);
}

std::string referencePrint(const std::string& text)
{
    auto result = std::string("\"");

    for (auto c: text)
    {
        if (c == '"')
            result += "\\\"";
        else if (c == '\\')
            result += "\\\\";
        else if (c == '\n')
            result += "\\n";
        else if (c == '\0')
            result += "\\u0000";
        else if (c == '\x1F')
            result += "\\u001f";
        else
            result += c;
    }

    return result + "\"";
}

bool printsAsReference(const std::string& text)
{
    return Miro::Json::print(Miro::Json::Value(text)) == referencePrint(text);
}

// Calls function with the filler at each length up to maxLength, with one byte
// replaced at each position in turn. True when every call returned true.
template <typename Function>
bool atEveryPosition(char special, Function function)
{
    auto allMatch = true;

    for (auto length = std::size_t {1}; length <= maxLength; ++length)
    {
        auto text = filler(length);

        for (auto position = std::size_t {0}; position < length; ++position)
        {
            auto original = text[position];
            text[position] = special;
            allMatch = function(text) && allMatch;
            text[position] = original;
        }
    }

    return allMatch;
}

auto parseClean = test("String scan: parse clean strings") = []
{
    for (auto length = std::size_t {0}; length <= maxLength; ++length)
    {
        auto text = filler(length);

        check(actualParse("\"" + text + "\"") == Outcome {text, {}});
        check(parsesAsReference("\"" + text + "\""));
    }
};

auto parseUnterminated = test("String scan: parse unterminated strings") = []
{
    for (auto length = std::size_t {0}; length <= maxLength; ++length)
    {
        auto text = "\"" + filler(length);
        auto message = "expected '\"' but reached end of input";

        check(actualParse(text) == failure(length + 1, message));
        check(parsesAsReference(text));
        check(parsesAsReference(text + "\\"));
    }
};

auto parseBreaks = test("String scan: parse a break at every position") = []
{
    // '\0', '\n' and '\x1F' are accepted verbatim inside a string.
    for (auto special: {'"', '\\', '\0', '\n', '\x1F'})
    {
        check(atEveryPosition(special,
                              [](const std::string& text)
                              {
                                  return parsesAsReference("\"" + text + "\"")
                                         && parsesAsReference("\"" + text);
                              }));
    }
};

auto parseEscapes = test("String scan: parse an escape at every position") = []
{
    // The replaced byte grows into a valid escape, so the scan resumes after it.
    check(atEveryPosition('\n',
                          [](const std::string& text)
                          {
                              auto json = text;
                              json.replace(json.find('\n'), 1, "\\n");
                              auto expected = Outcome {text, {}};

                              return actualParse("\"" + json + "\"") == expected
                                     && parsesAsReference("\"" + json);
                          }));
};

auto parseAlignments = test("String scan: parse at every alignment") = []
{
    for (auto alignment = std::size_t {0}; alignment < 64; ++alignment)
    {
        auto allMatch = true;

        for (auto length = std::size_t {0}; length <= maxLength; ++length)
        {
            auto text = "\"" + filler(length);

            allMatch = parsesAsReference(text, alignment) && allMatch;
            allMatch = parsesAsReference(text + "\"", alignment) && allMatch;
            allMatch = parsesAsReference(text + "\\n\"", alignment) && allMatch;
        }

        check(allMatch);
    }
};

// Each string starts at its own offset into the document, with much more input
// behind it than the string is long.
auto parseManyStrings = test("String scan: parse an array of every length") = []
{
    auto json = std::string("[");

    for (auto length = std::size_t {0}; length <= maxLength; ++length)
        json += "\"" + filler(length) + "\",";

    auto value = Miro::Json::parse(json + "\"\"]");

    for (auto length = std::size_t {0}; length <= maxLength; ++length)
        check(value[static_cast<int>(length)].asString() == filler(length));
};

auto printClean = test("String scan: print clean strings") = []
{
    for (auto length = std::size_t {0}; length <= maxLength; ++length)
        check(printsAsReference(filler(length)));
};

auto printBreaks = test("String scan: print an escape at every position") = []
{
    for (auto special: {'"', '\\', '\0', '\n', '\x1F'})
        check(atEveryPosition(special, printsAsReference));
};

// After an escape the next run starts at any offset into the string.
auto printAlignments = test("String scan: print runs at every alignment") = []
{
    for (auto offset = std::size_t {0}; offset < 64; ++offset)
    {
        auto allMatch = true;

        for (auto length = std::size_t {0}; length <= maxLength; ++length)
        {
            auto text = filler(offset) + "\"" + filler(length);

            allMatch = printsAsReference(text) && allMatch;
            allMatch = printsAsReference(text + "\\") && allMatch;
        }

        check(allMatch);
    }
};

} // namespace

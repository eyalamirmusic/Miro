#include "Json.h"
#include "Number.h"
#include "StringScan.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <iostream>

namespace Miro::Json
{

void printTo(std::string& output,
             const Value& value,
             const PrintOptions& options,
             int depth);

// A quote, a backslash or a control byte below 0x20 can't go out verbatim
// inside a JSON string. Bytes from 0x7F up all can.
static bool needsEscape(char c)
{
    return static_cast<unsigned char>(c) < 0x20 || c == '"' || c == '\\';
}

// The bytes that needsEscape(), for the scans in StringScan.h.
struct EscapedBytes
{
    static bool contains(char c) { return needsEscape(c); }

    static bool anyIn(Detail::ByteWord word)
    {
        return word.hasBelow(0x20) || word.has('"') || word.has('\\');
    }

    static constexpr auto byteClass = esimd::anyOf('"', '\\') | esimd::below(0x20);
};

// c must be a byte that needsEscape().
static void printEscape(std::string& output, char c)
{
    switch (c)
    {
        case '"':
            output += "\\\"";
            break;
        case '\\':
            output += "\\\\";
            break;
        case '\b':
            output += "\\b";
            break;
        case '\f':
            output += "\\f";
            break;
        case '\n':
            output += "\\n";
            break;
        case '\r':
            output += "\\r";
            break;
        case '\t':
            output += "\\t";
            break;
        default:
        {
            auto buf = Miro::Array<char, 8> {};
            std::snprintf(buf.data(),
                          static_cast<std::size_t>(buf.size()),
                          "\\u%04x",
                          static_cast<unsigned>(static_cast<unsigned char>(c)));
            output += buf.data();
        }
    }
}

static void printBytes(std::string& output, const std::string& str)
{
    for (auto c: str)
    {
        if (needsEscape(c))
            printEscape(output, c);
        else
            output += c;
    }
}

// findEscape(begin, end) gives the first byte that needs escaping, or end.
template <typename FindEscape>
static void
    printRuns(std::string& output, const std::string& str, FindEscape findEscape)
{
    auto* current = str.data();
    auto* end = current + str.size();

    while (current != end)
    {
        auto* next = findEscape(current, end);
        output.append(current, static_cast<std::size_t>(next - current));

        if (next == end)
            break;

        printEscape(output, *next);
        current = next + 1;
    }
}

static void printShortRuns(std::string& output, const std::string& str)
{
    printRuns(output,
              str,
              [](const char* begin, const char* end)
              { return Detail::findNearStringBreak(begin, end, EscapedBytes {}); });
}

// Out of line, to keep the code that every short string runs through small.
MIRO_NOINLINE static void printLongRuns(std::string& output, const std::string& str)
{
    printRuns(output,
              str,
              [](const char* begin, const char* end)
              { return Detail::findStringBreak(begin, end, EscapedBytes {}); });
}

void printString(std::string& output, const std::string& str)
{
    // Up to this size (keys like "id" and "name"), an append() per run
    // doesn't pay for itself: with a cutoff of 3, pretty-printed records
    // were 7% slower than byte by byte (gcc on an M1 Max, measured).
    constexpr auto tinySize = std::size_t {5};

    output += '"';

    if (str.size() <= tinySize)
        printBytes(output, str);
    else if (Detail::isNearScanFaster(str.size()))
        printShortRuns(output, str);
    else
        printLongRuns(output, str);

    output += '"';
}

template <typename T>
void printWithToChars(std::string& output, T number)
{
    auto buffer = Miro::Array<char, 48> {};
    auto* first = buffer.data();
    auto [ptr, ec] = std::to_chars(first, first + buffer.size(), number);
    output.append(first, ptr);
}

void printInteger(std::string& output, std::int64_t number)
{
    printWithToChars(output, number);
}

// The shortest round-trip spelling of an integral double can be bare
// digits ("1", "-0"), which reads back as an integer. A ".0" makes it a
// double again without changing its value or its sign.
void printIntegralAsDouble(std::string& output, double number)
{
    auto mark = output.size();
    Detail::appendShortestDouble(output, number);

    auto written = std::string_view(output).substr(mark);

    if (written.find_first_of(".eE") == std::string_view::npos)
        output += ".0";
}

// Every finite number round-trips. Infinity and NaN have no JSON
// spelling at all, so they go out as null.
void printDouble(std::string& output, double number, const PrintOptions& options)
{
    if (!std::isfinite(number))
    {
        output += "null";
        return;
    }

    if (options.keepDoublesAsDoubles && number == std::trunc(number))
    {
        printIntegralAsDouble(output, number);
        return;
    }

    constexpr auto limit = 9223372036854775808.0;

    if (number == std::trunc(number) && number >= -limit && number < limit)
    {
        printInteger(output, static_cast<std::int64_t>(number));
        return;
    }

    Detail::appendShortestDouble(output, number);
}

// The indented layout is used above indent 0, or at any indent when
// asked for; a negative indent counts as 0.
bool printsLineBreaks(const PrintOptions& options)
{
    return options.indent > 0 || options.breakLines;
}

void writeIndent(std::string& output, const PrintOptions& options, int depth)
{
    auto width = options.indent > 0 ? options.indent : 0;

    output += '\n';
    output.append(static_cast<std::size_t>(width) * static_cast<std::size_t>(depth),
                  ' ');
}

void printArray(std::string& output,
                const Array& array,
                const PrintOptions& options,
                int depth)
{
    output += '[';

    if (array.empty())
    {
        output += ']';
        return;
    }

    auto first = true;

    for (const auto& element: array)
    {
        if (!first)
            output += ',';

        first = false;

        if (printsLineBreaks(options))
            writeIndent(output, options, depth + 1);

        printTo(output, element, options, depth + 1);
    }

    if (printsLineBreaks(options))
        writeIndent(output, options, depth);

    output += ']';
}

void printObject(std::string& output,
                 const Object& object,
                 const PrintOptions& options,
                 int depth)
{
    output += '{';

    if (object.empty())
    {
        output += '}';
        return;
    }

    auto first = true;

    for (const auto& [key, value]: object)
    {
        if (!first)
            output += ',';

        first = false;

        if (printsLineBreaks(options))
            writeIndent(output, options, depth + 1);

        printString(output, key);
        output += ':';

        if (printsLineBreaks(options))
            output += ' ';

        printTo(output, value, options, depth + 1);
    }

    if (printsLineBreaks(options))
        writeIndent(output, options, depth);

    output += '}';
}

void printTo(std::string& output,
             const Value& value,
             const PrintOptions& options,
             int depth)
{
    if (value.isNull())
    {
        output += "null";
    }
    else if (value.isBool())
    {
        output += value.asBool() ? "true" : "false";
    }
    else if (value.isInteger())
    {
        printInteger(output, value.asInteger());
    }
    else if (value.isNumber())
    {
        printDouble(output, value.asNumber(), options);
    }
    else if (value.isString())
    {
        printString(output, value.asString());
    }
    else if (value.isArray())
    {
        printArray(output, value.asArray(), options, depth);
    }
    else if (value.isObject())
    {
        printObject(output, value.asObject(), options, depth);
    }
}

std::string print(const Value& valueToUse, int indentToUse)
{
    auto options = PrintOptions {};
    options.indent = indentToUse;
    return print(valueToUse, options);
}

std::string print(const Value& valueToUse, const PrintOptions& optionsToUse)
{
    auto result = std::string {};
    printTo(result, valueToUse, optionsToUse, 0);
    return result;
}

void log(const Value& valueToUse, int indentToUse)
{
    std::cout << print(valueToUse, indentToUse) << std::endl;
}

} // namespace Miro::Json

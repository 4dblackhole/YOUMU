#include "TestSupport.h"
#include "TestCases.h"
#include "GameScene/MusicSelectScene/Submodules/JsonReader.h"
#include <chrono>
#include <string>
#include <type_traits>
#include <vector>

namespace tests
{
    namespace
    {
        // Reads {"a": <unsigned>, "b": "<text>"} and skips every other member.
        struct Pair
        {
            std::uint64_t a{};
            std::string b;
            bool failed{};
        };
        Pair ReadPair(const std::string_view text)
        {
            JsonReader in(text);
            Pair pair;
            in.Object([&](const std::string &key) {
                if (key == "a")
                    pair.a = in.Unsigned();
                else if (key == "b")
                    pair.b = in.String();
                else
                    in.Skip();
            });
            in.End();
            pair.failed = in.Failed();
            return pair;
        }
        std::string Nested(const std::size_t depth)
        {
            return "{\"a\":1,\"x\":" + std::string(depth, '[') + std::string(depth, ']') + "}";
        }
    } // namespace

    void TestJsonReader()
    {
        static_assert(!std::is_constructible_v<JsonReader, std::string>, "A temporary string cannot be read: it ends first.");
        const auto good = ReadPair(" {\"x\": {\"y\": [true, false, null, -1.5e3, \"s\"]}, \"a\": 42,\r\n \"b\": "
                                   "\"\\u00e9\\uD83C\\uDFB5\\n\\\"\"} ");
        Require(!good.failed && good.a == 42 && good.b == "\xC3\xA9\xF0\x9F\x8E\xB5\n\"",
                "Members in any order, skipped values, escapes and surrogate pairs read.");

        const std::vector<std::string_view> refused{
            "{\"a\":1,\"a\":2}",            // a key given twice
            "{\"a\":01}",                   // a leading zero
            "{\"a\":-1}",                   // a sign
            "{\"a\":1.5}",                  // a fraction
            "{\"a\":1e2}",                  // an exponent
            "{\"a\":18446744073709551616}", // past 64 bits
            "{\"b\":\"\\uD800\"}",          // a lone high surrogate
            "{\"b\":\"\\uDC00\"}",          // a lone low surrogate
            "{\"b\":\"\xFF\"}",             // not UTF-8
            "{\"b\":\"\x01\"}",             // a raw control character
            "{\"b\":\"\\q\"}",              // an unknown escape
            "{\"b\":\"open",                // no closing quote
            "{\"a\":1,}",                   // a trailing comma
            "{\"a\":1} 2",                  // text after the value
            "{\"x\":tru}",                  // a cut literal
            "{\"x\":1.}",                   // a cut number
            "",                             // nothing
        };
        for (const auto text : refused)
            Require(ReadPair(text).failed, "Invalid JSON fails: " + std::string(text));

        // After a failure every call reads nothing; a new reader on good text works again.
        JsonReader broken("{\"a\":x, \"b\":\"text\"}");
        std::string afterFailure = "unchanged";
        broken.Object([&](const std::string &key) {
            if (key == "b")
                afterFailure = broken.String();
            else
                static_cast<void>(broken.Unsigned());
        });
        Require(broken.Failed() && afterFailure == "unchanged", "A failed reader stops reading.");
        Require(broken.String().empty() && broken.Unsigned() == 0, "A failed reader returns empty values.");
        Require(!ReadPair("{\"a\":7}").failed && ReadPair("{\"a\":7}").a == 7, "A new reader reads good text after a failure.");

        // A caller's own refusal fails the reader too.
        JsonReader refusedByCaller("{\"a\":1}");
        refusedByCaller.Object([&](const std::string &) { refusedByCaller.Fail(); });
        Require(refusedByCaller.Failed(), "Fail marks the reader failed.");

        // Nesting is limited where it is skipped (32 values deep, as the converter result reader always allowed).
        Require(!ReadPair(Nested(32)).failed && ReadPair(Nested(33)).failed, "Skipped values nest at most 32 deep.");

        // Size: a long array and a long string read in linear time.
        constexpr std::size_t Count = 200000;
        std::string many = "[";
        for (std::size_t i = 0; i < Count; ++i)
            many += (i == 0 ? "" : ",") + std::to_string(i);
        many += "]";
        const auto started = std::chrono::steady_clock::now();
        JsonReader array(many);
        std::uint64_t sum{};
        array.Array([&] { sum += array.Unsigned(); });
        array.End();
        // The reader borrows its text, so the text outlives it.
        const std::string quoted = "\"" + std::string(4 * 1024 * 1024, 'x') + "\"";
        JsonReader longString(quoted);
        const auto text = longString.String();
        const auto elapsed = std::chrono::steady_clock::now() - started;
        Require(!array.Failed() && sum == Count * (Count - 1) / 2 && text.size() == 4 * 1024 * 1024,
                "A long array and a long string read whole.");
        Require(elapsed < std::chrono::seconds{2}, "Reading 200000 numbers and 4 MiB of text stays fast.");
    }
} // namespace tests

#include "RecordCondition.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace
{
    [[nodiscard]] bool IsSignOrDot(const unsigned char ch)
    {
        return ch == '.' || ch == '-' || ch == '+';
    }
    // Words hold field names, numbers and literals; '_' may continue a word but not start one.
    [[nodiscard]] bool StartsWord(const unsigned char ch)
    {
        return std::isalnum(ch) || IsSignOrDot(ch);
    }
    [[nodiscard]] bool ContinuesWord(const unsigned char ch)
    {
        return StartsWord(ch) || ch == '_';
    }
    // First characters of <, >, =, ! and their two-character forms.
    [[nodiscard]] bool StartsComparison(const char ch)
    {
        constexpr std::string_view First = "<>=!";
        return First.find(ch) != std::string_view::npos;
    }
    // Second characters of <=, >=, ==, != and <>.
    [[nodiscard]] bool CompletesComparison(const char first, const char second)
    {
        return second == '=' || (first == '<' && second == '>');
    }
    [[nodiscard]] bool IsEqualityOperator(const std::string_view op)
    {
        constexpr std::array<std::string_view, 4> Operators{"=", "==", "!=", "<>"};
        return std::ranges::find(Operators, op) != Operators.end();
    }
    [[nodiscard]] bool IsOrderingOperator(const std::string_view op)
    {
        constexpr std::array<std::string_view, 4> Operators{">", ">=", "<", "<="};
        return std::ranges::find(Operators, op) != Operators.end();
    }

    // A flag is 0/1 or false/true and binds as 0 or 1.
    [[nodiscard]] std::optional<RecordCondition::Value> FlagValue(const std::string &value)
    {
        if (value == "true" || value == "1")
            return 1.0;
        if (value == "false" || value == "0")
            return 0.0;
        return std::nullopt;
    }
    // A seed is an unsigned 64-bit number and binds as its decimal text.
    [[nodiscard]] std::optional<RecordCondition::Value> SeedValue(const std::string &value)
    {
        std::uint64_t seed{};
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), seed);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
            return std::nullopt;
        return std::to_string(seed);
    }
    // A number is any finite decimal and binds as the double nearest to it (std::from_chars; SQLite's own conversion of
    // the text may miss that by the last digit).
    [[nodiscard]] std::optional<RecordCondition::Value> NumberValue(const std::string &value)
    {
        double number{};
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
        const bool whole = parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size();
        if (!whole || !std::isfinite(number))
            return std::nullopt;
        return number;
    }

    // How one kind of record field is compared: whether it also takes <, <=, > and >=, and its value as bound
    // (nothing for a value it does not take).
    struct FieldKind
    {
        bool ordered{};
        std::optional<RecordCondition::Value> (*value)(const std::string &){};
    };
    constexpr FieldKind Number{true, NumberValue};
    constexpr FieldKind Flag{false, FlagValue};
    constexpr FieldKind Seed{false, SeedValue};

    constexpr const char *InvalidQuery =
        "Invalid record query. Use option comparisons with AND, OR, NOT and parentheses.";

    // Recursive descent over the condition. The first problem ends the parse: once `problem_` is set every
    // step returns at once, so the message is the one the earliest failing token gives.
    // A mode option's key as the lower-case word the tokenizer reads.
    [[nodiscard]] std::string Lowered(std::string_view key)
    {
        std::string lowered;
        for (const char ch : key)
            lowered += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return lowered;
    }

    class Parser
    {
      public:
        // modeOptions is borrowed for the parse only (RecordCondition::Parse).
        Parser(std::string_view source, std::span<const ModeOptionDefinition> modeOptions)
            : source_(source), modeOptions_(modeOptions)
        {
            Next();
        }
        std::variant<RecordCondition, std::string> Run()
        {
            if (token_.empty())
                return RecordCondition{"1", {}};
            output_.sql = Expression(0);
            if (!token_.empty())
                Fail();
            if (problem_)
                return std::move(*problem_);
            return std::move(output_);
        }

      private:
        // Keeps the first problem; the empty text it returns is never used.
        std::string Fail(std::string problem = InvalidQuery)
        {
            if (!problem_)
                problem_ = std::move(problem);
            return {};
        }
        void Next()
        {
            while (!source_.empty() && std::isspace(static_cast<unsigned char>(source_.front())))
                source_.remove_prefix(1);
            token_.clear();
            if (source_.empty())
                return;
            const char first = source_.front();
            if (StartsWord(static_cast<unsigned char>(first)))
            {
                while (!source_.empty())
                {
                    const auto ch = static_cast<unsigned char>(source_.front());
                    if (!ContinuesWord(ch))
                        break;
                    token_ += static_cast<char>(std::tolower(ch));
                    source_.remove_prefix(1);
                }
            }
            else
            {
                token_ += first;
                source_.remove_prefix(1);
                if (!source_.empty() && StartsComparison(first) && CompletesComparison(first, source_.front()))
                {
                    token_ += source_.front();
                    source_.remove_prefix(1);
                }
            }
        }
        std::string Expression(unsigned depth)
        {
            auto left = Conjunction(depth);
            while (!problem_ && token_ == "or")
            {
                Next();
                left = "(" + left + " OR " + Conjunction(depth) + ")";
            }
            return left;
        }
        std::string Conjunction(unsigned depth)
        {
            auto left = Term(depth);
            while (!problem_ && token_ == "and")
            {
                Next();
                left = "(" + left + " AND " + Term(depth) + ")";
            }
            return left;
        }
        std::string Term(unsigned depth)
        {
            if (depth >= 32 || ++terms_ > 128)
                return Fail();
            if (token_ == "not")
            {
                Next();
                return "(NOT " + Term(depth + 1) + ")";
            }
            if (token_ == "(")
            {
                Next();
                auto value = Expression(depth + 1);
                if (problem_)
                    return {};
                if (token_ != ")")
                    return Fail();
                Next();
                return "(" + value + ")";
            }
            // Fixed identifiers are the only SQL text produced from a name.
            static const std::unordered_map<std::string, std::pair<std::string, const FieldKind *>> fields{
                {"judgelevel", {"JudgeLevel", &Number}},
                {"random", {"Random", &Flag}},
                {"mirror", {"Mirror", &Flag}},
                {"metronome", {"Metronome", &Flag}},
                {"accelerate", {"Accelerate", &Number}},
                {"scrollspeed", {"ScrollSpeed", &Number}},
                {"scrollunit", {"ScrollUnit", &Number}},
                {"scrollbpm", {"CASE WHEN ScrollUnit=1 THEN ScrollSpeed ELSE NULL END", &Number}},
                {"ignorescrolleffects", {"IgnoreScrollEffects", &Flag}},
                {"randomprobability", {"RandomProbability", &Number}},
                {"randomseed", {"RandomSeed", &Seed}},
                {"preservemusicpitch", {"PreserveMusicPitch", &Flag}},
                {"preservehitsoundpitch", {"PreserveHitSoundPitch", &Flag}},
                {"judgeoverride", {"JudgeOverride", &Flag}},
                {"hpgauge", {"HpGauge", &Number}},
                {"completed", {"Completed", &Flag}},
                {"cleared", {"Cleared", &Flag}},
                {"pausemenuused", {"PauseMenuUsed", &Flag}}};
            const auto field = fields.find(token_);
            if (field != fields.end())
            {
                Next();
                return Comparison(field->second.first, *field->second.second);
            }
            const auto *modeOption = FindModeOptionField(token_);
            if (modeOption == nullptr)
                return Fail("Unknown record query field: " + token_);
            Next();
            // The key binds as a value, like the number; only the fixed text below becomes SQL.
            output_.values.push_back(modeOption->key);
            // The condition is on Plays (PlayRecordStore::Query).
            return Comparison("EXISTS (SELECT 1 FROM PlayModeOptions o WHERE o.PlayId = Plays.Id AND "
                              "o.Key = ? AND o.Value",
                              Number, ")");
        }
        // `<operator> <value>` after a field: the SQL comparison with the value bound.
        // `close` ends the field's own SQL (the mode option subquery's parenthesis).
        std::string Comparison(const std::string &name, const FieldKind &kind, const char *close = "")
        {
            const auto op = token_;
            if (!IsEqualityOperator(op) && !IsOrderingOperator(op))
                return Fail();
            if (!kind.ordered && !IsEqualityOperator(op))
                return Fail();
            Next();
            auto value = kind.value(token_);
            if (!value)
                return Fail();
            output_.values.push_back(std::move(*value));
            Next();
            return "(" + name + " " + op + " ?" + close + ")";
        }
        // The records' mode's option whose key is `word` in any case, or null.
        [[nodiscard]] const ModeOptionDefinition *FindModeOptionField(const std::string &word) const
        {
            const auto found = std::ranges::find_if(modeOptions_, [&word](const ModeOptionDefinition &definition)
                                                    { return Lowered(definition.key) == word; });
            return found == modeOptions_.end() ? nullptr : &*found;
        }
        std::string_view source_; // style-allow(reference-member): one call
        std::span<const ModeOptionDefinition> modeOptions_; // style-allow(reference-member): one call
        std::string token_;
        unsigned terms_{};
        RecordCondition output_;
        std::optional<std::string> problem_;
    };
} // namespace
std::variant<RecordCondition, std::string> RecordCondition::Parse(std::string_view condition,
                                                                  std::span<const ModeOptionDefinition> modeOptions)
{
    if (condition.size() > 2048)
        return "Record query is too long (maximum 2048 characters).";
    return Parser(condition, modeOptions).Run();
}

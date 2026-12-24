#pragma once
#include "Mode/ModeOptions.h"
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>
struct RecordCondition
{
    // A number binds as the double it names, so it compares equal to the same stored double; text binds as it is.
    using Value = std::variant<std::string, double>;
    std::string sql;
    std::vector<Value> values;
    // The condition as SQL with bound values, or why it is not a record query a player may write. Besides the
    // fixed option fields, the keys of `modeOptions` (the records' mode's own options, matched case-insensitively)
    // are numeric fields read from the PlayModeOptions table.
    [[nodiscard]] static std::variant<RecordCondition, std::string> Parse(
        std::string_view condition, std::span<const ModeOptionDefinition> modeOptions = {});
};

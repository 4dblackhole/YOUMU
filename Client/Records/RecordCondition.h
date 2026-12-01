#pragma once
#include "Mode/ModeOptions.h"
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>
struct RecordCondition
{
    std::string sql;
    std::vector<std::string> values;
    // The condition as SQL with bound values, or why it is not a record query a player may write. Besides the
    // fixed option fields, the keys of `modeOptions` (the records' mode's own options, matched case-insensitively)
    // are numeric fields read from the PlayModeOptions table.
    [[nodiscard]] static std::variant<RecordCondition, std::string> Parse(
        std::string_view condition, std::span<const ModeOptionDefinition> modeOptions = {});
};

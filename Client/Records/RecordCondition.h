#pragma once
#include <string>
#include <string_view>
#include <variant>
#include <vector>
struct RecordCondition
{
    std::string sql;
    std::vector<std::string> values;
    // The condition as SQL with bound values, or why it is not a record query a player may write.
    [[nodiscard]] static std::variant<RecordCondition, std::string> Parse(std::string_view condition);
};

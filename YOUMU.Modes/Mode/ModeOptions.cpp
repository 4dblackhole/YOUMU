#include "Mode/ModeOptions.h"
#include <algorithm>
#include <cctype>
#include <format>

std::optional<int> ModeOptionValues::Find(const std::string_view key) const
{
    const auto found = values_.find(key);
    return found == values_.end() ? std::nullopt : std::optional{found->second};
}

void ModeOptionValues::Set(const std::string_view key, const int value)
{
    values_.insert_or_assign(std::string(key), value);
}

const ModeOptionDefinition *FindModeOption(const std::span<const ModeOptionDefinition> definitions,
                                           const std::string_view key) noexcept
{
    const auto found = std::ranges::find(definitions, key, &ModeOptionDefinition::key);
    return found == definitions.end() ? nullptr : &*found;
}

int ModeOptionValue(const ModeOptionValues &values, const ModeOptionDefinition &definition)
{
    return values.Find(definition.key).value_or(definition.defaultValue);
}

std::optional<std::string> ModeOptionProblem(const ModeOptionValues &values,
                                             const std::span<const ModeOptionDefinition> definitions)
{
    for (const auto &definition : definitions)
    {
        const auto chosen = values.Find(definition.key);
        if (chosen && !definition.Contains(*chosen))
            return std::format("Invalid play options: {} {}..{} required.", definition.problemName,
                               definition.minimum, definition.maximum);
    }
    return std::nullopt;
}

std::string ModeOptionNodeName(const std::string_view key)
{
    std::string name(key);
    if (!name.empty())
        name.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(name.front())));
    return name;
}

void FillModeOptionDefaults(ModeOptionValues &values, const std::span<const ModeOptionDefinition> definitions)
{
    for (const auto &definition : definitions)
        if (!values.Find(definition.key))
            values.Set(definition.key, definition.defaultValue);
}

std::optional<std::string> PrepareModeOptions(ModeOptionValues &values,
                                              const std::span<const ModeOptionDefinition> definitions)
{
    if (auto problem = ModeOptionProblem(values, definitions))
        return problem;
    // Built aside and moved in whole, so a caller never sees a half-prepared set.
    ModeOptionValues prepared;
    for (const auto &definition : definitions)
        prepared.Set(definition.key, ModeOptionValue(values, definition));
    values = std::move(prepared);
    return std::nullopt;
}

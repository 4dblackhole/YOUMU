#pragma once
#include <optional>
#include <string>
#include <utility>
#include <variant>

// The audio device the player chose last (Option.ini DriverIndex and DriverName).
// The output's default device.
struct DefaultAudioDriver
{
    [[nodiscard]] bool operator==(const DefaultAudioDriver &) const = default;
};
// The device of that name. Its number tells devices of one name apart; numbers change between runs.
struct NamedAudioDriver
{
    std::string name;
    std::optional<int> index;
    [[nodiscard]] bool operator==(const NamedAudioDriver &) const = default;
};
// The device of that number, whatever its name; only a file edited by hand says this.
struct NumberedAudioDriver
{
    int index{};
    [[nodiscard]] bool operator==(const NumberedAudioDriver &) const = default;
};
using SavedAudioDriver = std::variant<DefaultAudioDriver, NamedAudioDriver, NumberedAudioDriver>;

// What the file's two keys hold.
[[nodiscard]] inline std::optional<int> DriverIndexOf(const SavedAudioDriver &driver)
{
    if (const auto *const named = std::get_if<NamedAudioDriver>(&driver))
        return named->index;
    if (const auto *const numbered = std::get_if<NumberedAudioDriver>(&driver))
        return numbered->index;
    return std::nullopt;
}
[[nodiscard]] inline std::string DriverNameOf(const SavedAudioDriver &driver)
{
    const auto *const named = std::get_if<NamedAudioDriver>(&driver);
    return named != nullptr ? named->name : std::string{};
}
// The choice the two keys make together; an empty name names no device.
[[nodiscard]] inline SavedAudioDriver MakeSavedAudioDriver(std::string name, const std::optional<int> index)
{
    if (!name.empty())
        return NamedAudioDriver{std::move(name), index};
    if (index)
        return NumberedAudioDriver{*index};
    return DefaultAudioDriver{};
}

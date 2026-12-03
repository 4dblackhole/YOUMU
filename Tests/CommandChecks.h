#pragma once
#include <optional>
#include <variant>

// Whether a view asked for this command: Asks<SongSelectCommand::Launch>(view.Update(input, 0)).
template <class Command, class... Commands>
[[nodiscard]] bool Asks(const std::optional<std::variant<Commands...>> &asked)
{
    return asked && std::holds_alternative<Command>(*asked);
}

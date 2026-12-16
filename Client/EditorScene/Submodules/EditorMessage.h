#pragma once
#include "Model/Submodules/EditError.h"
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

class TextCatalog;

// What the editor's status line or an alert says. The editor's own messages are a key of the text table
// (Client/Texts/Languages, section [Editor.errors]) with the values for its {} places, read in the player's language
// when shown; messages of the chart library, the engine and the system, which have no key, are text as given. The code
// that refuses something needs no text table: only the view that shows the message reads one.
class EditorMessage final
{
  public:
    EditorMessage() = default;
    // The editor's message `key` ("Editor.errors.<name>"); each argument, shown the same way, fills the next {} of
    // its text.
    [[nodiscard]] static EditorMessage Keyed(std::string_view key, std::vector<EditorMessage> arguments = {});
    // Text as given (UTF-8): a reason the chart library, the engine or the system wrote.
    [[nodiscard]] static EditorMessage Literal(std::string text);
    // A chart library refusal, which is text as given.
    [[nodiscard]] static EditorMessage From(const EditError &error)
    {
        return Literal(error.message);
    }
    [[nodiscard]] static std::optional<EditorMessage> From(const std::optional<EditError> &error);

    [[nodiscard]] bool Empty() const noexcept
    {
        return key_.empty() && literal_.empty();
    }
    // The text to show: the key's text in the player's language with its arguments, or the literal text.
    [[nodiscard]] std::wstring Show(const TextCatalog &texts) const;
    [[nodiscard]] std::string ShowUtf8(const TextCatalog &texts) const;
    // For a log or a failure with no text table at hand: the key, or the literal text.
    [[nodiscard]] std::string_view Describe() const noexcept
    {
        return key_.empty() ? literal_ : key_;
    }
    // For tests: the key (empty for a literal) and the literal text (empty for a keyed message).
    [[nodiscard]] std::string_view Key() const noexcept
    {
        return key_;
    }
    [[nodiscard]] std::string_view LiteralText() const noexcept
    {
        return literal_;
    }

    friend bool operator==(const EditorMessage &, const EditorMessage &) = default;

  private:
    std::string key_;
    std::vector<EditorMessage> arguments_;
    std::string literal_;
};

// Moves a checked value into `target`, or gives why there is none: a chart library refusal (EditError) as its text,
// an editor message as it is. For a chain of checked steps, each one `if (auto refused = Assign(...)) return refused;`.
template <class T, class Error>
[[nodiscard]] std::optional<EditorMessage> Assign(T &target, std::variant<T, Error> value)
{
    if (auto *const refused = std::get_if<Error>(&value))
    {
        if constexpr (std::is_same_v<Error, EditError>)
            return EditorMessage::From(*refused);
        else
            return std::move(*refused);
    }
    target = std::get<T>(std::move(value));
    return std::nullopt;
}
// The same for a checked value with no reason of its own (Rational::TryAdd): `missing` says why there is none.
template <class T>
[[nodiscard]] std::optional<EditorMessage> Assign(T &target, std::optional<T> value, const EditorMessage &missing)
{
    if (!value)
        return missing;
    target = std::move(*value);
    return std::nullopt;
}

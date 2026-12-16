#include "EditorMessage.h"
#include "EditorSupport.h"
#include "Texts/TextCatalog.h"
#include "Utf8/Utf8.h"
#include <utility>

namespace
{
    // `pattern` with each {} replaced by the next argument; a {} past the last argument stays as it is.
    std::wstring Fill(const std::wstring_view pattern, const std::vector<EditorMessage> &arguments,
                      const TextCatalog &texts)
    {
        constexpr std::wstring_view Place = L"{}";
        std::wstring result;
        std::size_t from = 0;
        for (const auto &argument : arguments)
        {
            const auto at = pattern.find(Place, from);
            if (at == std::wstring_view::npos)
                break;
            result.append(pattern.substr(from, at - from)).append(argument.Show(texts));
            from = at + Place.size();
        }
        return result.append(pattern.substr(from));
    }
} // namespace

EditorMessage EditorMessage::Keyed(const std::string_view key, std::vector<EditorMessage> arguments)
{
    EditorMessage message;
    message.key_ = key;
    message.arguments_ = std::move(arguments);
    return message;
}

EditorMessage EditorMessage::Literal(std::string text)
{
    EditorMessage message;
    message.literal_ = std::move(text);
    return message;
}

std::optional<EditorMessage> EditorMessage::From(const std::optional<EditError> &error)
{
    if (!error)
        return std::nullopt;
    return From(*error);
}

std::wstring EditorMessage::Show(const TextCatalog &texts) const
{
    if (key_.empty())
        return utf8::ToWideLossy(literal_);
    return Fill(texts.Get(key_), arguments_, texts);
}

std::string EditorMessage::ShowUtf8(const TextCatalog &texts) const
{
    return utf8::ToUtf8Lossy(Show(texts));
}

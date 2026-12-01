#include "Parsing/Submodules/ParserSupport.h"

std::optional<MusicalPosition> ParseMusicalPosition(std::string_view value,
                                                    const std::int64_t implicitMeasure) noexcept
{
    value = Trim(value);
    if (value.empty() || std::ranges::any_of(value, [](const char character) {
            return std::isspace(static_cast<unsigned char>(character)) != 0;
        }))
    {
        return std::nullopt;
    }
    std::int64_t measure = implicitMeasure;
    const std::size_t measureSeparator = value.find(',');
    if (measureSeparator != std::string_view::npos)
    {
        const std::optional<std::int64_t> explicitMeasure =
            ParseInteger<std::int64_t>(value.substr(0, measureSeparator));
        if (!explicitMeasure)
        {
            return std::nullopt;
        }
        measure = *explicitMeasure;
        value = Trim(value.substr(measureSeparator + 1));
    }

    const std::size_t slash = value.find('/');
    if (slash == std::string_view::npos || value.find('/', slash + 1) != std::string_view::npos)
    {
        return std::nullopt;
    }
    const std::optional<std::int64_t> numerator = ParseInteger<std::int64_t>(value.substr(0, slash));
    const std::optional<std::int64_t> denominator = ParseInteger<std::int64_t>(value.substr(slash + 1));
    if (!numerator || !denominator)
    {
        return std::nullopt;
    }
    if (*denominator <= 0 || *numerator < 0)
    {
        return std::nullopt;
    }
    if (measure < 0 || measure >= MaximumMeasureCount)
    {
        return std::nullopt;
    }
    return MusicalPosition{measure, Rational{*numerator, *denominator}};
}

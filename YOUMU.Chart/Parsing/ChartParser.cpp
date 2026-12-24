#include "Parsing/Submodules/ParserSupport.h"

ParseResult<MusicDocument> ChartParser::ParseMusicFile(const std::filesystem::path &path) const
{
    return ParseFile<MusicDocument>(path, [this](const auto &text, const auto &source) { return ParseMusic(text, source); });
}

ParseResult<PatternDocument> ChartParser::ParsePatternFile(
    const std::filesystem::path &path) const
{
    return ParseFile<PatternDocument>(path, [this](const auto &text, const auto &source) { return ParsePattern(text, source); });
}

ParseResult<EffectDocument> ChartParser::ParseEffectFile(
    const std::filesystem::path &path) const
{
    return ParseFile<EffectDocument>(path, [this](const auto &text, const auto &source) { return ParseEffect(text, source); });
}

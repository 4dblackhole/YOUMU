#include "Catalog/HashedChartFile.h"
#include "Catalog/ChartHash.h"
#include "Parsing/ChartParser.h"
#include "Parsing/Submodules/ParserSupport.h"

namespace
{
    // Opening a small chart file costs more than parsing it, so the file is opened once for both.
    template <class Document, class ParseText>
    [[nodiscard]] HashedDocument<Document> ReadHashed(const std::filesystem::path &path, const ParseText parseText)
    {
        HashedDocument<Document> read;
        read.parsed = ParseFile<Document>(path, [&](const std::string &text, const std::filesystem::path &source)
        {
            read.contentHash = ChartBytesHash(text);
            return parseText(text, source);
        });
        return read;
    }
} // namespace

HashedDocument<PatternDocument> ReadHashedPattern(const std::filesystem::path &path, const ChartParser &parser)
{
    return ReadHashed<PatternDocument>(path, [&parser](const std::string &text, const std::filesystem::path &source)
                                       { return parser.ParsePattern(text, source); });
}

HashedDocument<EffectDocument> ReadHashedEffect(const std::filesystem::path &path, const ChartParser &parser)
{
    return ReadHashed<EffectDocument>(path, [&parser](const std::string &text, const std::filesystem::path &source)
                                      { return parser.ParseEffect(text, source); });
}

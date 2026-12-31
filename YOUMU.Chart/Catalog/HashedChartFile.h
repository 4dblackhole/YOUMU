#pragma once
#include "Model/Submodules/EffectDocument.h"
#include "Model/Submodules/PatternDocument.h"
#include <filesystem>
#include <optional>
#include <string>

class ChartParser;

// What one read of a chart file gives: its document and the hash of the same bytes (ChartHash.h ChartBytesHash). Whoever
// needs both reads the file here once, since the editor may replace it between two reads. A file that cannot be read has
// an Error and no hash; without the system SHA-256 provider the document has no hash either.
template <class Document> struct HashedDocument
{
    ParseResult<Document> parsed;
    std::optional<std::string> contentHash;
};

[[nodiscard]] HashedDocument<PatternDocument> ReadHashedPattern(const std::filesystem::path &path, const ChartParser &parser);
[[nodiscard]] HashedDocument<EffectDocument> ReadHashedEffect(const std::filesystem::path &path, const ChartParser &parser);

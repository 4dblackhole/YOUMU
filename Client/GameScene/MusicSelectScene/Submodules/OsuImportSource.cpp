#include "OsuImportSource.h"
#include "Submodules/PackNameList.h"
#include "Utf8/Utf8.h"

namespace
{
    // A document's first notation as the converter's list writes it: the Latin spelling, and the original beside it
    // when the document has both.
    [[nodiscard]] osu_taiko::Notation NotationOf(const std::vector<std::string> &notations,
                                                 const std::string &romanized)
    {
        const auto first = notations.empty() ? std::string{} : notations.front();
        return romanized.empty() ? osu_taiko::Notation{first, {}} : osu_taiko::Notation{romanized, first};
    }
    [[nodiscard]] osu_taiko::PackNameEntry EntryOf(const ListedOsuChart &chart)
    {
        osu_taiko::PackNameEntry entry{.file = utf8::PathToUtf8Lossy(chart.file.filename()),
                                       .chartName = chart.chartName};
        auto artist = NotationOf(chart.music.artists, chart.music.romanizedArtist);
        auto title = NotationOf(chart.music.names, chart.music.romanizedName);
        // The list takes both names or neither. A song that lacks one has it from the file, and keeps the file's.
        if (artist.Empty() || title.Empty())
            return entry;
        entry.artist = std::move(artist);
        entry.title = std::move(title);
        return entry;
    }
} // namespace

std::vector<ListedOsuChart> ListedOsuCharts(const SongCatalogEntry &song, const std::optional<std::size_t> pattern)
{
    std::vector<ListedOsuChart> charts;
    for (std::size_t index = 0; index < song.patterns.size(); ++index)
        if (pattern.value_or(index) == index)
            charts.push_back({song.patterns[index].patternPath, song.music, song.patterns[index].pattern.name});
    return charts;
}

std::string OsuNameList(const std::span<const ListedOsuChart> charts)
{
    std::vector<osu_taiko::PackNameEntry> entries;
    entries.reserve(charts.size());
    for (const auto &chart : charts)
        entries.push_back(EntryOf(chart));
    return osu_taiko::WritePackNameList({}, entries);
}

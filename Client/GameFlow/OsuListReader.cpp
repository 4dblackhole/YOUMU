#include "GameFlow/OsuListReader.h"
#include "OsuChartReading.h"
#include "PackNames.h"
#include "Submodules/PackNameList.h"

#include <algorithm>
#include <chrono>
#include <utility>
#include <vector>

namespace
{
    constexpr int TaikoMode = 1; // The Mode line of a .osu file.

    // The times of the first note and of the last note's end.
    [[nodiscard]] std::optional<std::pair<RhythmTime, RhythmTime>> NoteTimes(const TimedChart &chart)
    {
        std::optional<RhythmTime> first, last;
        for (const auto &note : chart.notes)
        {
            const auto end = note.longNote ? note.longNote->end : note.time;
            first = first ? std::min(*first, note.time) : note.time;
            last = last ? std::max(*last, end) : end;
        }
        if (!first)
            return std::nullopt;
        return std::pair{*first, *last};
    }

    // The list keeps what the library reads, but for the chart's maker, which names no song.
    [[nodiscard]] OsuFileNames Kept(osu_taiko::OsuNames names)
    {
        return {std::move(names.title),         std::move(names.titleUnicode), std::move(names.artist),
                std::move(names.artistUnicode), std::move(names.version),      std::move(names.audio)};
    }
    [[nodiscard]] osu_taiko::OsuNames Asked(const OsuFileNames &names)
    {
        return {.title = names.title,
                .titleUnicode = names.titleUnicode,
                .artist = names.artist,
                .artistUnicode = names.artistUnicode,
                .version = names.version,
                .audio = names.audio};
    }
} // namespace

OsuFileReading OsuListReader::Read(const std::string_view text, const std::filesystem::path &path) const
{
    OsuFileReading reading{Kept(osu_taiko::ReadOsuNames(text)), {}};
    // The head is read alone first: most .osu files are of another mode.
    if (osu_taiko::ReadOsuMode(text) != TaikoMode)
        return reading;
    auto read = osu_taiko::ReadOsuListing(text, path);
    if (auto *const refused = std::get_if<Diagnostic>(&read))
    {
        reading.chart = std::move(*refused);
        return reading;
    }
    auto &listing = std::get<osu_taiko::OsuListing>(read);
    OsuListedChart listed{std::move(listing.music), {}, osu_taiko::IsBlankChart(osu_taiko::ReadOsuNotes(text))};
    listed.chart.pattern = std::move(listing.pattern);
    listed.chart.noteCount = listing.chart.notes.size();
    listed.chart.bpmRange = listing.bpmRange;
    if (const auto times = NoteTimes(listing.chart))
    {
        listed.chart.chartLengthSeconds = std::chrono::duration<double>(times->second - times->first).count();
        listed.chart.chartEndSeconds = std::max(0.0, std::chrono::duration<double>(times->second).count());
    }
    reading.chart = std::move(listed);
    return reading;
}

OsuFolderKind OsuListReader::KindOf(const std::span<const OsuFileNames *const> files) const
{
    std::vector<osu_taiko::OsuNames> names;
    names.reserve(files.size());
    for (const auto *const file : files)
        names.push_back(Asked(*file));
    return {osu_taiko::HasSeveralAudios(names), osu_taiko::IsPack(names)};
}

void OsuListReader::NamePackCharts(const std::span<const OsuFileNames *const> library,
                                   const std::span<const OsuPackChart> charts) const
{
    osu_taiko::NameLibrary known;
    for (const auto *const file : library)
        known.Add(Asked(*file));
    // By way of the entry a conversion with a name list takes, so an imported song is called what the list shows.
    for (const auto &[names, chart] : charts)
        osu_taiko::UseNames(osu_taiko::ListEntryOf({}, osu_taiko::GuessPackNames(Asked(names), known)), chart.music,
                            chart.chart.pattern);
}

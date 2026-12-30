#include "GameFlow/OsuListReader.h"
#include "OsuChartReading.h"
#include "PackNames.h"

#include <algorithm>
#include <chrono>
#include <utility>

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
} // namespace

OsuFileReading OsuListReader::Read(const std::string_view text, const std::filesystem::path &path) const
{
    OsuFileReading reading{osu_taiko::ReadOsuNames(text).audio, {}};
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

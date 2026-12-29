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

std::optional<std::variant<OsuListedChart, Diagnostic>> OsuListReader::Read(const std::string_view text,
                                                                            const std::filesystem::path &path) const
{
    // The head is read alone first: most files of an osu! folder are of another mode.
    if (osu_taiko::ReadOsuMode(text) != TaikoMode)
        return std::nullopt;
    auto read = osu_taiko::ReadOsuListing(text, path);
    if (auto *const refused = std::get_if<Diagnostic>(&read))
        return std::move(*refused);
    auto &listing = std::get<osu_taiko::OsuListing>(read);
    OsuListedChart listed{std::move(listing.music), {}};
    listed.chart.pattern = std::move(listing.pattern);
    listed.chart.noteCount = listing.chart.notes.size();
    listed.chart.bpmRange = listing.bpmRange;
    if (const auto times = NoteTimes(listing.chart))
    {
        listed.chart.chartLengthSeconds = std::chrono::duration<double>(times->second - times->first).count();
        listed.chart.chartEndSeconds = std::max(0.0, std::chrono::duration<double>(times->second).count());
    }
    return listed;
}

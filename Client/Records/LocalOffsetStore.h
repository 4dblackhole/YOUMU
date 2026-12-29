#pragma once
#include "Records/ChartSighting.h"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

// Per-chart local offsets in milliseconds (osu!-style), added to the global offset when a play session is compiled. An
// offset belongs to the chart's version, so the chart has it in any folder, and to its path, so an edited chart keeps
// it (TIME-01.9).
// UTF-8 text with up to two lines for each pattern path that has an offset:
//   <ms>\t<path>                      the offset; path is normalized, absolute and lowercase, as the play records key it
//   0\tchart:<version>|<path>         the version of the chart seen there last; its number is not used
// Builds before the second line read the first one and keep the second. An offset they change counts, because the number
// is only in the first line, and one they set to zero is gone with that line.
// Zero offsets are not stored. A missing file means every offset is zero. Changes from several threads or games wait for
// each other.
class LocalOffsetStore final
{
  public:
    explicit LocalOffsetStore(std::filesystem::path file) : file_(std::move(file)) {}
    // The offset of the chart's path, or without one the offset its version has at another path. Zero for an unknown
    // chart or an unreadable file.
    [[nodiscard]] std::int32_t Get(const ChartSighting &chart) const;
    // Sets it for the path and for every path whose chart has the same version. Rewrites the file atomically (temporary
    // file, then replace). Why it was not written, or nothing.
    [[nodiscard]] std::optional<std::string> Set(const ChartSighting &chart, std::int32_t milliseconds) const;
    // The patterns' files were read as these versions (a scan of the Songs folder). A path with an offset takes the
    // version as its chart's, whatever it was before; a path without one whose version has an offset elsewhere gets
    // that offset. Paths not seen stay as they are. Writes only when something changed. Why it failed, or nothing.
    [[nodiscard]] std::optional<std::string> See(std::span<const ChartSighting> sightings) const;
    // Values are clamped to this range in both directions.
    static constexpr std::int32_t Limit = 1000;

  private:
    std::filesystem::path file_;
};

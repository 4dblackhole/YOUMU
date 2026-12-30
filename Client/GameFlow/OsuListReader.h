#pragma once
#include "Catalog/IOsuListReader.h"

// The game's reader of .osu charts for the song list, by the OsuTaikoConverter library like OsuChartReader. Only taiko
// charts are listed. The counts and lengths are those a play of the file has, and the song list shows them as it does a
// YMP's.
class OsuListReader final : public IOsuListReader
{
  public:
    [[nodiscard]] std::optional<std::variant<OsuListedChart, Diagnostic>> Read(
        std::string_view text, const std::filesystem::path &path) const override;
};

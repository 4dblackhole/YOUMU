#pragma once
#include "Catalog/IOsuListReader.h"

// The game's reader of .osu charts for the song list, by the OsuTaikoConverter library like OsuChartReader. Only taiko
// charts are listed. The counts and lengths are those a play of the file has, and the song list shows them as it does a
// YMP's.
class OsuListReader final : public IOsuListReader
{
  public:
    [[nodiscard]] OsuFileReading Read(std::string_view text, const std::filesystem::path &path) const override;
    [[nodiscard]] OsuFolderKind KindOf(std::span<const OsuFileNames *const> files) const override;
    void NamePackCharts(std::span<const OsuFileNames *const> library,
                        std::span<const OsuPackChart> charts) const override;
};

#pragma once
#include "Catalog/SongCatalog.h"
#include "Model/Submodules/NotationText.h"
#include "SongFilter.h"
#include "SongFavorites.h"
#include "Mode/PlayOptions.h"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The charts one song shows, as indices into its patterns: a filter's list, or every chart in order. It borrows
// SongSelectionState's filter list, so it is used before the state rebuilds its visible songs.
class VisiblePatternList final
{
  public:
    // Every chart of a song that has count charts.
    [[nodiscard]] static VisiblePatternList All(const std::size_t count) noexcept
    {
        return VisiblePatternList{std::nullopt, count};
    }
    [[nodiscard]] static VisiblePatternList Filtered(const std::span<const std::size_t> indices) noexcept
    {
        return VisiblePatternList{indices, indices.size()};
    }
    [[nodiscard]] std::size_t size() const noexcept
    {
        return count_;
    }
    [[nodiscard]] bool empty() const noexcept
    {
        return count_ == 0;
    }
    [[nodiscard]] std::size_t operator[](const std::size_t position) const noexcept
    {
        return filtered_ ? (*filtered_)[position] : position;
    }
    [[nodiscard]] std::size_t front() const noexcept
    {
        return (*this)[0];
    }
    [[nodiscard]] std::size_t back() const noexcept
    {
        return (*this)[count_ - 1];
    }
    // Where the chart is in the list; empty when the song does not show it.
    [[nodiscard]] std::optional<std::size_t> PositionOf(const std::size_t index) const noexcept
    {
        if (!filtered_)
            return index < count_ ? std::optional<std::size_t>{index} : std::nullopt;
        const auto found = std::ranges::find(*filtered_, index);
        if (found == filtered_->end())
            return std::nullopt;
        return static_cast<std::size_t>(found - filtered_->begin());
    }

  private:
    VisiblePatternList(const std::optional<std::span<const std::size_t>> filtered, const std::size_t count) noexcept
        : filtered_(filtered), count_(count)
    {
    }
    std::optional<std::span<const std::size_t>> filtered_; // Empty when every chart is shown.
    std::size_t count_{};
};

class SongSelectionState final
{
  public:
    enum class SortMode : std::size_t
    {
        Difficulty,
        Title,
        Artist,
        BaseBpm,
    };

    enum class LaunchErrorKind : std::uint8_t
    {
        Catalog,
        UnsupportedMode,
        Pattern,
    };
    // Why the last start failed, shown in the song panel.
    struct LaunchError
    {
        LaunchErrorKind kind{};
        std::string detail; // UTF-8; empty when the failure gave no text.
    };

    PlayOptions playOptions_;
    std::string selectedMode_{"Taiko"};
    SongCatalogLoadResult catalog_;
    bool catalogLoading_{};
    std::optional<std::uint64_t> selectedDurationMicroseconds_;
    std::vector<std::size_t> visibleSongIndices_;
    std::size_t focusedSongPosition_{};
    std::size_t selectedPatternIndex_{};
    SortMode sortMode_{SortMode::Difficulty};
    // The notation the list shows; name and artist order follow it. The view copies the option here.
    TextNotation notation_{TextNotation::First};
    std::wstring searchText_;
    SongFilter filter_;
    SongFavorites favorites_;
    std::uint64_t favoriteFolder_{}; // Zero selects All.
    std::optional<LaunchError> launchError_; // Empty while nothing failed.

    void RebuildVisibleSongs();
    void MergeCatalogProgress(std::vector<SongCatalogEntry> entries);
    void FinishCatalog(SongCatalogLoadResult catalog);
    void MoveSongFocus(const int delta);
    void MoveDifficultyFocus(const int delta);
    void SelectVisibleSong(const std::size_t visiblePosition);
    void SelectPattern(std::size_t index);
    // Keeps the focus inside the visible songs and the selected chart inside the focused song's charts.
    void ClampSelection() noexcept;
    void SetLaunchError(LaunchErrorKind kind, std::string detail);
    void ClearLaunchError() noexcept;
    // The charts the song shows, without copying them.
    [[nodiscard]] VisiblePatternList VisiblePatterns(std::size_t catalogIndex) const noexcept;
    // A copy of VisiblePatterns, for a caller that keeps the list.
    [[nodiscard]] std::vector<std::size_t> VisiblePatternIndices(std::size_t catalogIndex) const;
    [[nodiscard]] std::size_t VisiblePatternCount(std::size_t catalogIndex) const noexcept;
  private:
    // The three steps of RebuildVisibleSongs.
    void FilterVisibleSongs();
    void SortVisibleSongs();
    // Focuses the song that had the focus if it is still listed, and keeps its chart when that is still shown.
    void RestoreFocus(std::optional<std::size_t> previousCatalogIndex, std::size_t previousPatternIndex);
    using SelectionPaths = std::pair<std::filesystem::path, std::filesystem::path>;
    [[nodiscard]] SelectionPaths CurrentSelectionPaths() const;
    void RestoreSelection(const SelectionPaths& paths);
    bool patternsFiltered_{};
    std::vector<std::vector<std::size_t>> filteredPatterns_;
};

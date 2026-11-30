#pragma once
#include "Catalog/SongCatalog.h"
#include "Model/Submodules/NotationText.h"
#include "SongFilter.h"
#include "SongFavorites.h"
#include "Mode/PlayOptions.h"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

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

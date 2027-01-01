#pragma once
#include "Catalog/SongCatalog.h"
#include "Model/Submodules/NotationText.h"
#include "SongFilter.h"
#include "SongFavorites.h"
#include "Mode/PlayOptions.h"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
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
    // style-allow(reference-member): ClientLogic: no engine dependency
    std::optional<std::span<const std::size_t>> filtered_; // Empty when every chart is shown.
    std::size_t count_{};
};

// A catalog song's texts as song select shows, sorts and searches them. SongSelectionState makes them when the song or
// the notation changes, and lends them; nothing decodes them again per request.
struct SongTexts
{
    // In the chosen notation (song_select::SongTitle and ArtistName): the title, and the artist (empty without one).
    std::wstring title, artist;
    // Lowercase title and artist (a dash without one), for the Title and Artist sorts.
    std::wstring titleKey, artistKey;
    // Folded for comparison (song_select::FoldSearchText): the names of the song and of its charts (the file name
    // without any), artists, chart makers and romanized lines, which search compares; the song's tags; and each chart's tags in
    // pattern order. Search compares the tags too, and the filter's Tag row only the tags.
    std::vector<std::wstring> names;
    std::vector<std::wstring> tags;
    std::vector<std::vector<std::wstring>> patternTags;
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

    // What song select shows and has chosen.
    [[nodiscard]] const ChosenPlayOptions &CurrentPlayOptions() const noexcept { return playOptions_; }
    [[nodiscard]] const std::string &Mode() const noexcept { return selectedMode_; }
    [[nodiscard]] const SongCatalogLoadResult &Catalog() const noexcept { return catalog_; }
    [[nodiscard]] bool CatalogLoading() const noexcept { return catalogLoading_; }
    // The listed songs as indices into the catalog, in the list's order.
    [[nodiscard]] const std::vector<std::size_t> &VisibleSongs() const noexcept { return visibleSongIndices_; }
    // The focused song's place in VisibleSongs, and the selected chart's index in that song.
    [[nodiscard]] std::size_t FocusedPosition() const noexcept { return focusedSongPosition_; }
    [[nodiscard]] std::size_t PatternIndex() const noexcept { return selectedPatternIndex_; }
    // The focused song and the selected chart; null when nothing is listed or the song has no such chart.
    [[nodiscard]] const SongCatalogEntry *FocusedSong() const noexcept;
    // Where the catalog has the song of this YMM path; nothing without it.
    [[nodiscard]] std::optional<std::size_t> CatalogIndexOf(const std::filesystem::path &song) const;
    // A catalog song's texts in the current notation (catalogIndex below Catalog().songs.size()), and the focused
    // song's (null when nothing is listed). They change with the catalog and the notation.
    [[nodiscard]] const SongTexts &Texts(std::size_t catalogIndex) const noexcept;
    [[nodiscard]] const SongTexts *FocusedTexts() const noexcept;
    [[nodiscard]] const SongCatalogPattern *SelectedPattern() const noexcept;
    [[nodiscard]] SortMode Sort() const noexcept { return sortMode_; }
    [[nodiscard]] TextNotation Notation() const noexcept { return notation_; }
    [[nodiscard]] const std::wstring &SearchText() const noexcept { return searchText_; }
    [[nodiscard]] const SongFilter &Filter() const noexcept { return filter_; }
    [[nodiscard]] const SongFavorites &Favorites() const noexcept { return favorites_; }
    // The chosen collection; none lists all songs.
    [[nodiscard]] std::optional<std::uint64_t> FavoriteFolder() const noexcept { return favoriteFolder_; }
    // The Songs folder whose songs are listed; none lists those of every folder.
    [[nodiscard]] const std::optional<std::filesystem::path> &SongFolder() const noexcept { return songFolder_; }
    // Empty while nothing failed.
    [[nodiscard]] const std::optional<LaunchError> &Error() const noexcept { return launchError_; }

    void SetPlayOptions(ChosenPlayOptions options) { playOptions_ = std::move(options); }
    void SetMode(std::string mode) { selectedMode_ = std::move(mode); }
    // These change which songs are listed or their order, so each lists the songs again.
    void SetSort(SortMode sort);
    // The notation the list shows; name and artist order follow it. The view copies the option here.
    void SetNotation(TextNotation notation);
    void SetSearchText(std::wstring text);
    void SetFilter(SongFilter filter);
    void SelectFavoriteFolder(std::optional<std::uint64_t> folder);
    void ShowSongFolder(std::optional<std::filesystem::path> root);
    // Takes collections that were not read yet (LoadFavorites reads them).
    void UseFavorites(SongFavorites favorites);
    // Why some collections could not be read; nothing when all were.
    [[nodiscard]] std::optional<std::string> LoadFavorites();
    // Why the collections could not be saved, and nothing changed then; nothing when they were.
    [[nodiscard]] std::optional<std::string> SaveFavorites(SongFavoritesValues values);

    void RebuildVisibleSongs();
    // Changes what the client calculated for each chart (SongCatalogPattern::calculatedDifficulty) in place. The list
    // keeps its songs and order until RebuildVisibleSongs.
    void UpdateCharts(const std::function<void(SongCatalogPattern &)> &update);
    void SetCatalogLoading(bool loading) noexcept { catalogLoading_ = loading; }
    void MergeCatalogProgress(std::vector<SongCatalogEntry> entries);
    void FinishCatalog(SongCatalogLoadResult catalog);
    // Forgets the songs of every other Songs folder; the selection stays when its song does.
    void KeepSongFolders(std::span<const std::filesystem::path> roots);
    // Forgets the songs when song select shuts down.
    void DropSongs() noexcept;
    // Focuses this song and chart (by YMM and YMP path) as soon as the catalog lists them, as an osu! import that just
    // placed them asks: the song first if its chart is not listed yet, then the chart. When the search, the filter or
    // the collection tab hides them, those are cleared. The request ends once the chart is focused, when a finished
    // catalog still lacks it, or when the user moves the focus or changes the search, the filter or the tab.
    void FocusWhenListed(std::filesystem::path song, std::filesystem::path pattern);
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
    // What the Difficulty and BaseBpm sorts order a catalog song by; infinite, so last, for a song without it.
    [[nodiscard]] double LowestDifficulty(std::size_t catalogIndex) const;
    [[nodiscard]] double FirstBaseBpm(std::size_t catalogIndex) const;
    // Focuses the song that had the focus if it is still listed, and keeps its chart when that is still shown.
    void RestoreFocus(std::optional<std::size_t> previousCatalogIndex, std::size_t previousPatternIndex);
    // The focused song and chart by path, and where they stood (the visible position and the chart's row), for a
    // catalog that replaces the list.
    struct SelectionPaths
    {
        std::filesystem::path song, pattern;
        std::size_t position{}, row{};
    };
    [[nodiscard]] SelectionPaths CurrentSelectionPaths() const;
    // Focuses the same song and chart again; a song that is gone leaves the focus at its place (the song after it, or
    // the last one), and a chart that is gone leaves it at the chart's row.
    void RestoreSelection(const SelectionPaths& paths);
    // What FocusWhenListed asked for and has not focused yet.
    struct FocusRequest
    {
        std::filesystem::path song, pattern;
    };
    // Focuses the request's song and chart if the catalog lists them; done once the chart is focused.
    void ApplyFocusRequest();
    // Makes songTexts_ and songIndices_ for the whole catalog (a new one), or one song's texts again (a song a scan
    // batch added or changed). Every change to catalog_ calls one of them.
    void IndexCatalog();
    void IndexSong(std::size_t catalogIndex);
    ChosenPlayOptions playOptions_;
    std::string selectedMode_{"Taiko"};
    SongCatalogLoadResult catalog_;
    // Made from catalog_ and notation_ when they change: each song's texts in catalog order, and each song's catalog
    // index by its YMM path (for scan batches that update songs already listed).
    std::vector<SongTexts> songTexts_;
    std::map<std::filesystem::path, std::size_t> songIndices_;
    bool catalogLoading_{};
    std::vector<std::size_t> visibleSongIndices_;
    std::size_t focusedSongPosition_{};
    std::size_t selectedPatternIndex_{};
    SortMode sortMode_{SortMode::Difficulty};
    TextNotation notation_{TextNotation::First};
    std::wstring searchText_;
    SongFilter filter_;
    SongFavorites favorites_;
    std::optional<std::uint64_t> favoriteFolder_;
    std::optional<std::filesystem::path> songFolder_;
    std::optional<LaunchError> launchError_;
    // The charts the filter or the collection keeps, per catalog song; none while charts are not filtered.
    std::optional<std::vector<std::vector<std::size_t>>> filteredPatterns_;
    std::optional<FocusRequest> focusRequest_;
};

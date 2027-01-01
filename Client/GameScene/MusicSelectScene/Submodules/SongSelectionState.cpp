#include "SongSelectionState.h"
#include "SongSelectionText.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <ranges>

using namespace song_select;

namespace
{
    // The song's title and artist in the notation, and their sort keys.
    void NameTexts(SongTexts &texts, const SongCatalogEntry &song, const TextNotation notation)
    {
        texts.title = SongTitle(song, notation);
        texts.artist = ArtistName(song, notation);
        texts.titleKey = Lowercase(texts.title);
        texts.artistKey = Lowercase(ShownArtist(texts.artist));
    }
    // Everything a song's texts hold; the names and tags do not depend on the notation.
    SongTexts MakeTexts(const SongCatalogEntry &song, const TextNotation notation)
    {
        SongTexts texts;
        NameTexts(texts, song, notation);
        if (song.music.names.empty())
            texts.names.push_back(FoldSearchText(song.metadataPath.stem().wstring()));
        for (const auto *values : {&song.music.names, &song.music.artists})
            for (auto &folded : FoldTexts(*values))
                texts.names.push_back(std::move(folded));
        // The romanized lines are searched whichever notation is shown.
        texts.names.push_back(FoldSearchText(DecodeDisplayText(song.music.romanizedName)));
        texts.names.push_back(FoldSearchText(DecodeDisplayText(song.music.romanizedArtist)));
        texts.tags = FoldTexts(song.music.tags);
        texts.patternTags.reserve(song.patterns.size());
        for (const auto &pattern : song.patterns)
        {
            texts.names.push_back(FoldSearchText(PatternName(pattern, TextNotation::First)));
            if (!pattern.pattern.romanizedName.empty())
                texts.names.push_back(FoldSearchText(DecodeDisplayText(pattern.pattern.romanizedName)));
            for (const auto &maker : pattern.pattern.makers)
                for (const auto *name : {&maker.name, &maker.romanized})
                    texts.names.push_back(FoldSearchText(DecodeDisplayText(*name)));
            texts.patternTags.push_back(FoldTexts(pattern.pattern.tags));
        }
        return texts;
    }
    // Every word must be part of one field: a name of the song or of a chart, an artist, a maker, a romanized line or a
    // tag.
    // Fields stay apart, so a word cannot span the end of one field and the start of the next.
    bool MatchesSearch(const SongTexts &texts, const std::span<const std::wstring> terms)
    {
        const auto inField = [](const std::wstring &term) {
            return [&term](const std::wstring &field) { return field.find(term) != std::wstring::npos; };
        };
        return std::ranges::all_of(terms, [&](const std::wstring &term) {
            const auto found = inField(term);
            const bool named = std::ranges::any_of(texts.names, found) || std::ranges::any_of(texts.tags, found);
            return named || std::ranges::any_of(texts.patternTags, [&found](const auto &tags) {
                return std::ranges::any_of(tags, found);
            });
        });
    }
} // namespace

const SongCatalogEntry *SongSelectionState::FocusedSong() const noexcept
{
    if (focusedSongPosition_ >= visibleSongIndices_.size())
        return nullptr;
    const auto index = visibleSongIndices_[focusedSongPosition_];
    return index < catalog_.songs.size() ? &catalog_.songs[index] : nullptr;
}

std::optional<std::size_t> SongSelectionState::CatalogIndexOf(const std::filesystem::path &song) const
{
    const auto found = songIndices_.find(song);
    return found != songIndices_.end() ? std::optional{found->second} : std::nullopt;
}

const SongTexts &SongSelectionState::Texts(const std::size_t catalogIndex) const noexcept
{
    return songTexts_[catalogIndex];
}

const SongTexts *SongSelectionState::FocusedTexts() const noexcept
{
    if (focusedSongPosition_ >= visibleSongIndices_.size())
        return nullptr;
    const auto index = visibleSongIndices_[focusedSongPosition_];
    return index < songTexts_.size() ? &songTexts_[index] : nullptr;
}

const SongCatalogPattern *SongSelectionState::SelectedPattern() const noexcept
{
    const auto *const song = FocusedSong();
    if (song == nullptr || selectedPatternIndex_ >= song->patterns.size())
        return nullptr;
    return &song->patterns[selectedPatternIndex_];
}

void SongSelectionState::SetSort(const SortMode sort)
{
    sortMode_ = sort;
    RebuildVisibleSongs();
}

void SongSelectionState::SetNotation(const TextNotation notation)
{
    if (notation_ != notation)
    {
        notation_ = notation;
        for (std::size_t index = 0; index < catalog_.songs.size(); ++index)
            NameTexts(songTexts_[index], catalog_.songs[index], notation_);
    }
    RebuildVisibleSongs();
}

void SongSelectionState::SetSearchText(std::wstring text)
{
    focusRequest_.reset();
    searchText_ = std::move(text);
    RebuildVisibleSongs();
}

void SongSelectionState::SetFilter(SongFilter filter)
{
    focusRequest_.reset();
    filter_ = std::move(filter);
    RebuildVisibleSongs();
}

void SongSelectionState::SelectFavoriteFolder(const std::optional<std::uint64_t> folder)
{
    focusRequest_.reset();
    favoriteFolder_ = folder;
    RebuildVisibleSongs();
}

void SongSelectionState::UseFavorites(SongFavorites favorites)
{
    favorites_ = std::move(favorites);
}

std::optional<std::string> SongSelectionState::LoadFavorites()
{
    return favorites_.Load();
}

std::optional<std::string> SongSelectionState::SaveFavorites(SongFavoritesValues values)
{
    auto problem = favorites_.Save(std::move(values));
    if (!problem)
        RebuildVisibleSongs();
    return problem;
}

void SongSelectionState::ShowSongFolder(std::optional<std::filesystem::path> root)
{
    focusRequest_.reset();
    songFolder_ = std::move(root);
    RebuildVisibleSongs();
}

void SongSelectionState::KeepSongFolders(const std::span<const std::filesystem::path> roots)
{
    const auto selection = CurrentSelectionPaths();
    const auto gone = [&roots](const std::filesystem::path &root) { return std::ranges::find(roots, root) == roots.end(); };
    std::erase_if(catalog_.songs, [&gone](const SongCatalogEntry &song) { return gone(song.songsRoot); });
    std::erase_if(catalog_.missingRoots, gone);
    IndexCatalog();
    RestoreSelection(selection);
}

void SongSelectionState::DropSongs() noexcept
{
    focusRequest_.reset();
    catalog_ = {};
    songTexts_.clear();
    songIndices_.clear();
    visibleSongIndices_.clear();
    focusedSongPosition_ = 0;
}

void SongSelectionState::IndexCatalog()
{
    songTexts_.clear();
    songIndices_.clear();
    songTexts_.reserve(catalog_.songs.size());
    for (std::size_t index = 0; index < catalog_.songs.size(); ++index)
    {
        songTexts_.push_back(MakeTexts(catalog_.songs[index], notation_));
        songIndices_.emplace(catalog_.songs[index].metadataPath, index);
    }
}

void SongSelectionState::IndexSong(const std::size_t catalogIndex)
{
    auto texts = MakeTexts(catalog_.songs[catalogIndex], notation_);
    if (catalogIndex < songTexts_.size())
        songTexts_[catalogIndex] = std::move(texts);
    else
        songTexts_.push_back(std::move(texts));
    songIndices_.emplace(catalog_.songs[catalogIndex].metadataPath, catalogIndex);
}

void SongSelectionState::RebuildVisibleSongs()
{
    std::optional<std::size_t> previousCatalogIndex;
    const std::size_t previousPatternIndex = selectedPatternIndex_;
    if (focusedSongPosition_ < visibleSongIndices_.size())
    {
        previousCatalogIndex = visibleSongIndices_[focusedSongPosition_];
    }
    FilterVisibleSongs();
    SortVisibleSongs();
    RestoreFocus(previousCatalogIndex, previousPatternIndex);
}

// The Songs folder, search, the collection tab and the filter: the songs to list and, while charts are filtered, their charts.
void SongSelectionState::FilterVisibleSongs()
{
    const auto terms = SplitSearchTerms(searchText_);
    const auto wantedTag = FoldSearchText(filter_.tag);
    const auto *folder = favoriteFolder_ ? favorites_.Values().Find(*favoriteFolder_) : nullptr;
    if (!folder) favoriteFolder_.reset();
    if (filter_.IsActive() || folder)
    {
        // The lists of the last filter are reused.
        auto &kept = filteredPatterns_ ? *filteredPatterns_ : filteredPatterns_.emplace();
        kept.resize(catalog_.songs.size());
        for (auto &indices : kept) indices.clear();
    }
    else filteredPatterns_.reset();
    visibleSongIndices_.clear();
    for (std::size_t index = 0; index < catalog_.songs.size(); ++index)
    {
        const auto &texts = songTexts_[index];
        const bool here = !songFolder_ || catalog_.songs[index].songsRoot == *songFolder_;
        if (here && MatchesSearch(texts, terms))
        {
            if (filteredPatterns_)
            {
                const auto &patterns = catalog_.songs[index].patterns;
                for (std::size_t pattern = 0; pattern < patterns.size(); ++pattern)
                {
                    const auto &hash = patterns[pattern].chartHash;
                    const bool inFolder = !folder || (hash && folder->charts.contains(*hash));
                    const SongFilterTags tags{wantedTag, texts.tags, texts.patternTags[pattern]};
                    if (inFolder && filter_.Matches(patterns[pattern], tags))
                        (*filteredPatterns_)[index].push_back(pattern);
                }
                if ((*filteredPatterns_)[index].empty()) continue;
            }
            visibleSongIndices_.push_back(index);
        }
    }
}

void SongSelectionState::UpdateCharts(const std::function<void(SongCatalogPattern &)> &update)
{
    for (auto &song : catalog_.songs)
        for (auto &pattern : song.patterns)
            update(pattern);
}

double SongSelectionState::LowestDifficulty(const std::size_t catalogIndex) const
{
    // Only the charts the song shows count, so a filtered song stands where its listed charts belong.
    double lowest = std::numeric_limits<double>::infinity();
    const auto shown = VisiblePatterns(catalogIndex);
    for (std::size_t position = 0; position < shown.size(); ++position)
    {
        const auto &difficulty = catalog_.songs[catalogIndex].patterns[shown[position]].calculatedDifficulty;
        if (difficulty && std::isfinite(*difficulty))
            lowest = std::min(lowest, *difficulty);
    }
    return lowest;
}

double SongSelectionState::FirstBaseBpm(const std::size_t catalogIndex) const
{
    const auto &patterns = catalog_.songs[catalogIndex].patterns;
    const double bpm = patterns.empty() ? 0.0 : patterns.front().pattern.baseBpm;
    return std::isfinite(bpm) && bpm > 0 ? bpm : std::numeric_limits<double>::infinity();
}

void SongSelectionState::SortVisibleSongs()
{
    if (sortMode_ == SortMode::BaseBpm || sortMode_ == SortMode::Difficulty)
    {
        const bool byBpm = sortMode_ == SortMode::BaseBpm;
        std::vector<double> keys(catalog_.songs.size());
        for (const auto index : visibleSongIndices_)
            keys[index] = byBpm ? FirstBaseBpm(index) : LowestDifficulty(index);
        std::ranges::stable_sort(visibleSongIndices_, {}, [&keys](const std::size_t index) { return keys[index]; });
    }
    else
    {
        const bool byArtist = sortMode_ == SortMode::Artist;
        const auto key = [this, byArtist](const std::size_t index) -> const std::wstring & {
            return byArtist ? songTexts_[index].artistKey : songTexts_[index].titleKey;
        };
        std::ranges::stable_sort(visibleSongIndices_, {}, key);
    }
}

void SongSelectionState::RestoreFocus(const std::optional<std::size_t> previousCatalogIndex,
                                      const std::size_t previousPatternIndex)
{
    focusedSongPosition_ = 0;
    if (previousCatalogIndex.has_value())
    {
        const auto found = std::ranges::find(visibleSongIndices_, *previousCatalogIndex);
        if (found != visibleSongIndices_.end())
        {
            focusedSongPosition_ =
                static_cast<std::size_t>(std::distance(visibleSongIndices_.begin(), found));
        }
    }
    const auto patterns = focusedSongPosition_ < visibleSongIndices_.size()
        ? VisiblePatterns(visibleSongIndices_[focusedSongPosition_]) : VisiblePatternList::All(0);
    // The same song keeps its difficulty (coming back from a play focuses the chart that was played);
    // otherwise the first visible difficulty is selected.
    const bool sameSong = previousCatalogIndex.has_value() &&
                          focusedSongPosition_ < visibleSongIndices_.size() &&
                          visibleSongIndices_[focusedSongPosition_] == *previousCatalogIndex;
    const bool keepsPattern = sameSong && patterns.PositionOf(previousPatternIndex).has_value();
    selectedPatternIndex_ = keepsPattern ? previousPatternIndex : (patterns.empty() ? 0 : patterns.front());
}

void SongSelectionState::FocusWhenListed(std::filesystem::path song, std::filesystem::path pattern)
{
    focusRequest_ = FocusRequest{std::move(song), std::move(pattern)};
    ApplyFocusRequest();
}

void SongSelectionState::ApplyFocusRequest()
{
    if (!focusRequest_)
        return;
    const auto sameFile = [](const std::filesystem::path &left, const std::filesystem::path &right) {
        return left.lexically_normal() == right.lexically_normal();
    };
    const auto song = std::ranges::find_if(catalog_.songs, [&](const SongCatalogEntry &entry) {
        return sameFile(entry.metadataPath, focusRequest_->song);
    });
    if (song == catalog_.songs.end())
        return;
    const auto catalogIndex = static_cast<std::size_t>(song - catalog_.songs.begin());
    const auto pattern = std::ranges::find_if(song->patterns, [&](const SongCatalogPattern &entry) {
        return sameFile(entry.patternPath, focusRequest_->pattern);
    });
    std::optional<std::size_t> patternIndex;
    if (pattern != song->patterns.end())
        patternIndex = static_cast<std::size_t>(pattern - song->patterns.begin());
    auto listed = std::ranges::find(visibleSongIndices_, catalogIndex);
    const bool songHidden = listed == visibleSongIndices_.end();
    const bool chartHidden = !songHidden && patternIndex && !VisiblePatterns(catalogIndex).PositionOf(*patternIndex);
    if (songHidden || chartHidden)
    {
        // The import's song is what the user wants to see now: the search, the filter and the tab stop hiding it.
        searchText_.clear();
        filter_ = {};
        favoriteFolder_.reset();
        RebuildVisibleSongs();
        listed = std::ranges::find(visibleSongIndices_, catalogIndex);
        if (listed == visibleSongIndices_.end())
            return;
    }
    focusedSongPosition_ = static_cast<std::size_t>(listed - visibleSongIndices_.begin());
    const auto patterns = VisiblePatterns(catalogIndex);
    selectedPatternIndex_ = patternIndex.value_or(patterns.empty() ? 0 : patterns.front());
    ClearLaunchError();
    if (patternIndex)
        focusRequest_.reset();
}

void SongSelectionState::MoveSongFocus(const int delta)
{
    if (visibleSongIndices_.empty())
    {
        return;
    }
    const std::ptrdiff_t target =
        std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(focusedSongPosition_) + delta, 0,
                                   static_cast<std::ptrdiff_t>(visibleSongIndices_.size() - 1));
    SelectVisibleSong(static_cast<std::size_t>(target));
}

void SongSelectionState::MoveDifficultyFocus(const int delta)
{
    if (visibleSongIndices_.empty())
    {
        return;
    }
    const auto patterns = VisiblePatterns(visibleSongIndices_[focusedSongPosition_]);
    const auto position = patterns.PositionOf(selectedPatternIndex_).value_or(0);
    if (delta < 0)
    {
        if (!patterns.empty() && position > 0)
        {
            SelectPattern(patterns[position - 1]);
            return;
        }
        if (focusedSongPosition_ > 0)
        {
            // Moving up from a song's first difficulty lands on the previous song's last one.
            SelectVisibleSong(focusedSongPosition_ - 1);
            const auto previous = VisiblePatterns(visibleSongIndices_[focusedSongPosition_]);
            if (!previous.empty())
            {
                SelectPattern(previous.back());
            }
        }
        return;
    }
    if (!patterns.empty() && position + 1 < patterns.size())
    {
        SelectPattern(patterns[position + 1]);
        return;
    }
    if (focusedSongPosition_ + 1 < visibleSongIndices_.size())
    {
        SelectVisibleSong(focusedSongPosition_ + 1);
    }
}

void SongSelectionState::SelectVisibleSong(const std::size_t visiblePosition)
{
    focusRequest_.reset();
    if (visiblePosition >= visibleSongIndices_.size())
    {
        return;
    }
    focusedSongPosition_ = visiblePosition;
    const auto patterns = VisiblePatterns(visibleSongIndices_[focusedSongPosition_]);
    selectedPatternIndex_ = patterns.empty() ? 0 : patterns.front();
    ClearLaunchError();
}

void SongSelectionState::SelectPattern(std::size_t index)
{
    focusRequest_.reset();
    if (focusedSongPosition_ >= visibleSongIndices_.size())
        return;
    const auto &patterns = catalog_.songs[visibleSongIndices_[focusedSongPosition_]].patterns;
    if (index >= patterns.size())
        return;
    if (!VisiblePatterns(visibleSongIndices_[focusedSongPosition_]).PositionOf(index))
        return;
    selectedPatternIndex_ = index;
    ClearLaunchError();
}

void SongSelectionState::ClampSelection() noexcept
{
    if (visibleSongIndices_.empty())
        return;
    focusedSongPosition_ = std::min(focusedSongPosition_, visibleSongIndices_.size() - 1);
    const auto &patterns = catalog_.songs[visibleSongIndices_[focusedSongPosition_]].patterns;
    if (!patterns.empty())
        selectedPatternIndex_ = std::min(selectedPatternIndex_, patterns.size() - 1);
}

std::size_t SongSelectionState::VisiblePatternCount(std::size_t catalogIndex) const noexcept
{
    return VisiblePatterns(catalogIndex).size();
}

VisiblePatternList SongSelectionState::VisiblePatterns(std::size_t catalogIndex) const noexcept
{
    if (catalogIndex >= catalog_.songs.size()) return VisiblePatternList::All(0);
    if (!filteredPatterns_) return VisiblePatternList::All(catalog_.songs[catalogIndex].patterns.size());
    if (catalogIndex >= filteredPatterns_->size()) return VisiblePatternList::Filtered({});
    return VisiblePatternList::Filtered((*filteredPatterns_)[catalogIndex]);
}

std::vector<std::size_t> SongSelectionState::VisiblePatternIndices(std::size_t catalogIndex) const
{
    const auto visible = VisiblePatterns(catalogIndex);
    std::vector<std::size_t> indices(visible.size());
    for (std::size_t position = 0; position < indices.size(); ++position)
        indices[position] = visible[position];
    return indices;
}

void SongSelectionState::SetLaunchError(const LaunchErrorKind kind, std::string detail)
{
    launchError_ = LaunchError{kind, std::move(detail)};
}

void SongSelectionState::ClearLaunchError() noexcept
{
    launchError_.reset();
}

SongSelectionState::SelectionPaths SongSelectionState::CurrentSelectionPaths() const
{
    const auto *const song = FocusedSong();
    if (song == nullptr)
        return {};
    const auto *const pattern = SelectedPattern();
    const auto visiblePatterns = VisiblePatterns(visibleSongIndices_[focusedSongPosition_]);
    std::size_t row = 0;
    while (row < visiblePatterns.size() && visiblePatterns[row] != selectedPatternIndex_)
        ++row;
    return {song->metadataPath, pattern != nullptr ? pattern->patternPath : std::filesystem::path{},
            focusedSongPosition_, row < visiblePatterns.size() ? row : 0};
}

void SongSelectionState::RestoreSelection(const SelectionPaths& paths)
{
    visibleSongIndices_.clear();
    focusedSongPosition_ = 0;
    RebuildVisibleSongs();
    if (visibleSongIndices_.empty() || paths.song.empty())
        return;
    const auto found = std::ranges::find(visibleSongIndices_, paths.song,
                                         [this](const std::size_t index) -> const std::filesystem::path & {
                                             return catalog_.songs[index].metadataPath;
                                         });
    const bool songKept = found != visibleSongIndices_.end();
    focusedSongPosition_ = songKept ? static_cast<std::size_t>(found - visibleSongIndices_.begin())
                                    : std::min(paths.position, visibleSongIndices_.size() - 1);
    const auto& song = catalog_.songs[visibleSongIndices_[focusedSongPosition_]];
    const auto visiblePatterns = VisiblePatterns(visibleSongIndices_[focusedSongPosition_]);
    if (visiblePatterns.empty())
    {
        selectedPatternIndex_ = 0;
        return;
    }
    // Another song starts on its first chart; the same song keeps its chart, or the chart now at its row.
    std::size_t row = songKept ? std::min(paths.row, visiblePatterns.size() - 1) : 0;
    for (std::size_t candidate = 0; songKept && candidate < visiblePatterns.size(); ++candidate)
        if (song.patterns[visiblePatterns[candidate]].patternPath == paths.pattern)
            row = candidate;
    selectedPatternIndex_ = visiblePatterns[row];
}

void SongSelectionState::MergeCatalogProgress(std::vector<SongCatalogEntry> entries)
{
    const auto selection = CurrentSelectionPaths();
    for (auto& entry : entries)
    {
        const auto known = songIndices_.find(entry.metadataPath);
        if (known == songIndices_.end())
        {
            catalog_.songs.push_back(std::move(entry));
            IndexSong(catalog_.songs.size() - 1);
        }
        else
        {
            auto& song = catalog_.songs[known->second];
            for (auto& pattern : entry.patterns)
            {
                const auto found = std::ranges::find(song.patterns, pattern.patternPath,
                                                     &SongCatalogPattern::patternPath);
                if (found == song.patterns.end()) song.patterns.push_back(std::move(pattern));
                else *found = std::move(pattern);
            }
            IndexSong(known->second);
        }
    }
    RestoreSelection(selection);
    ApplyFocusRequest();
}

void SongSelectionState::FinishCatalog(SongCatalogLoadResult catalog)
{
    const auto selection = CurrentSelectionPaths();
    catalog_ = std::move(catalog);
    IndexCatalog();
    catalogLoading_ = false;
    RestoreSelection(selection);
    // A finished catalog is all there is: a chart it does not list (refused when read) is not waited for.
    ApplyFocusRequest();
    focusRequest_.reset();
}

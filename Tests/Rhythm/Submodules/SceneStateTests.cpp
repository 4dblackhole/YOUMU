#include "EditorScene/Submodules/Modes/Taiko/TaikoEditorTool.h"
#include "GameFlow/GameplayLaunchStore.h"
#include "GameScene/MusicSelectScene/Submodules/MusicPlayerState.h"
#include "GameScene/MusicSelectScene/Submodules/SongSelectionState.h"
#include "GameScene/MusicSelectScene/Submodules/SongSelectionText.h"
#include "TestSupport.h"
#include "../../SongSelectionEdits.h"
#include <chrono>
#include <iostream>
#include <iterator>
#include <limits>

namespace tests
{
    namespace
    {
        // A filter's answer for one chart, with the folded tags SongSelectionState keeps for it (SongTexts).
        bool FilterKeeps(const SongFilter &filter, const SongCatalogEntry &song, const SongCatalogPattern &pattern)
        {
            const auto songTags = song_select::FoldTexts(song.music.tags);
            const auto patternTags = song_select::FoldTexts(pattern.pattern.tags);
            return filter.Matches(pattern, {song_select::FoldSearchText(filter.tag), songTags, patternTags});
        }
    } // namespace

    // HP, chart length and tag rows, and the row switches (UI-02 song filters).
    void TestSongFilterRows()
    {
        SongCatalogEntry song;
        song.music.tags = {"Cloud"};
        song.patterns.resize(1);
        auto &entry = song.patterns.front();
        entry.pattern.judgementLevel = JudgeLevel{12.5};
        entry.pattern.tags = {"\xE6\x98\x9F"}; // A non-Latin pattern tag (U+661F).
        entry.chartLengthSeconds = 95.0;
        SongFilter filter;
        filter.judgeLevel.minimum = 12.5;
        filter.length.maximum = 95.0;
        filter.tag = L"cloud";
        Require(filter.IsActive() && FilterKeeps(filter, song, entry),
                "JudgeLevel and length bounds are inclusive, and a tag matches the song's tags ignoring case.");
        filter.tag = L"\u661F";
        Require(FilterKeeps(filter, song, entry), "A tag also matches the pattern's own tags.");
        filter.tag = L"clou";
        Require(!FilterKeeps(filter, song, entry), "A tag must equal one tag; part of a tag is not enough.");
        filter.switchedOff[static_cast<std::size_t>(SongFilterRow::Tag)] = true;
        Require(FilterKeeps(filter, song, entry), "A switched-off row keeps its value and does not filter.");
        filter.length.maximum = 94.0;
        Require(!FilterKeeps(filter, song, entry), "Other rows keep filtering.");
        entry.chartLengthSeconds.reset();
        filter.length.maximum = 1000.0;
        Require(!FilterKeeps(filter, song, entry), "A chart without a known length is excluded by a length bound.");

        SongFilterDraft draft;
        constexpr auto notes = SongFilterRow::Notes;
        draft.SetValue(0, L"1000");
        Require(draft.IsRowOn(notes), "A first value turns the row's switch on by itself.");
        Require(draft.ToggleRow(notes) && !draft.IsRowOn(notes), "The switch turns the row off.");
        draft.SetValue(1, L"1500");
        draft.SetValue(0, L"1100");
        Require(!draft.IsRowOn(notes), "Editing values of a switched-off row leaves it off.");
        draft.SetValue(0, L" ");
        draft.SetValue(1, L"");
        draft.SetValue(0, L"900");
        Require(draft.IsRowOn(notes), "A row emptied and given a new first value turns on again.");
        Require(!draft.ToggleRow(SongFilterRow::JudgeLevel), "An empty row has no switch to turn.");
        draft.SetTag(L"Cloud");
        draft.ToggleRow(SongFilterRow::Tag);
        SongFilter parsed;
        Require(ParseSongFilter(draft, parsed) == SongFilterError::None && parsed.notes.minimum == 900 &&
                parsed.tag == L"Cloud",
                "Applying keeps switched-off values for reopening while only switched-on rows filter.");
        Require(parsed.switchedOff[static_cast<std::size_t>(SongFilterRow::Tag)] &&
                !parsed.IsRowActive(SongFilterRow::Tag) && parsed.IsActive(),
                "Applying keeps switched-off values for reopening while only switched-on rows filter.");
        const auto reopened = FormatSongFilter(parsed);
        Require(reopened.tag == L"Cloud" && !reopened.IsRowOn(SongFilterRow::Tag) && reopened.IsRowOn(notes),
                "Reopening restores values and switch states.");
    }

    void TestSongFilters()
    {
        SongSelectionState state;
        SongCatalogEntry song, other, empty;
        song.music.names = {"Angel Dream"};
        song.patterns.resize(3);
        for (auto &entry : song.patterns)
        {
            entry.pattern.mode = "Taiko";
            entry.noteCount = 100;
            entry.pattern.baseBpm = 150;
            entry.bpmRange = std::pair{1.0, 999.0};
        }
        auto unknown = song.patterns.front();
        unknown.noteCount.reset();
        SongFilter countFilter;
        countFilter.notes.minimum = 0;
        Require(!FilterKeeps(countFilter, song, unknown) && FilterKeeps(SongFilter{}, song, unknown),
            "Unknown logical counts are excluded only when a note-count bound is active.");
        song.patterns[0].pattern.baseBpm = 90;
        song.patterns[1].pattern.mode = "Other";
        other.music.names = {"Other"};
        other.patterns = {song.patterns[2]};
        EditCatalog(state, [&](auto &catalog) { catalog.songs = {song, other, empty}; });
        Require(!song.patterns[0].calculatedDifficulty, "Runtime difficulty starts uncalculated.");
        EditFilter(state, [&](auto &filter) { filter.mode = "Taiko"; });
        EditFilter(state, [&](auto &filter) { filter.bpm.minimum = 140; });
        EditFilter(state, [&](auto &filter) { filter.notes.maximum = 100; });
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{0, 1} &&
                    state.VisiblePatternIndices(0) == std::vector<std::size_t>{2},
                "All bounds must match the same pattern; BPM uses the base value, not its range.");
        Require(state.PatternIndex() == 2, "Selection keeps the real catalog pattern index.");
        state.SelectPattern(0);
        Require(state.PatternIndex() == 2, "Hidden patterns cannot be selected.");
        state.MoveDifficultyFocus(1);
        Require(state.FocusedPosition() == 1 && state.PatternIndex() == 0,
                "Keyboard navigation crosses filtered songs using actual pattern indices.");
        state.MoveDifficultyFocus(-1);
        Require(state.FocusedPosition() == 0 && state.PatternIndex() == 2, "Reverse filtered navigation.");
        state.SetSearchText(L"angel dream");
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{0}, "Metadata AND search composes with filters.");
        EditFilter(state, [&](auto &filter) { filter.difficulty.minimum = 0; });
        EditFilter(state, [&](auto &filter) { filter.difficulty.maximum = 0; });
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs().empty(), "An unknown calculated difficulty is not zero.");
        EditCatalog(state, [&](auto &catalog) { catalog.songs[0].patterns[2].calculatedDifficulty = 0; });
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{0}, "Known zero matches inclusive zero bounds.");
        EditCatalog(state, [&](auto &catalog) { catalog.songs[0].patterns[2].calculatedDifficulty = std::numeric_limits<double>::quiet_NaN(); });
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs().empty(), "Nonfinite calculated values are unavailable.");
        state.SetFilter({});
        state.SetSearchText({});
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs().size() == 3 && state.VisiblePatternCount(0) == 3,
                "Clearing filters restores all original patterns and songs without patterns.");

        // A digit is found however the name or the search writes it: full-width, raised, circled or plain.
        EditCatalog(state, [&](auto &catalog) {
            catalog.songs[0].music.names = {"\uff12\uff10\uff10\uff10 Beats"};
            catalog.songs[1].music.names = {"V\u00b3 No. 7"};
        });
        const std::array digits{std::pair{L"2000", std::size_t{0}}, std::pair{L"\uff12\uff10 beats", std::size_t{0}},
                                std::pair{L"v3", std::size_t{1}}, std::pair{L"\u2466 v\u00b3", std::size_t{1}}};
        for (const auto &[query, wanted] : digits)
        {
            state.SetSearchText(query);
            Require(state.VisibleSongs() == std::vector{wanted}, "Digits match in every form Unicode writes them.");
        }
        state.SetSearchText(L"2001");
        Require(state.VisibleSongs().empty(), "Another number is not found.");
        // Every maker of every chart is found, by the name and its romanized line, alone or with other words.
        EditCatalog(state, [&](auto &catalog) {
            catalog.songs[0].patterns[0].pattern.makers = {{"Konpaku Sariel", ""}};
            catalog.songs[0].patterns[2].pattern.makers = {{"First", ""}, {"妖夢", "Youmu"}};
            catalog.songs[1].patterns[0].pattern.makers = {{"Mew", ""}};
        });
        const std::array makers{std::pair{L"sariel", std::size_t{0}}, std::pair{L"妖夢", std::size_t{0}},
                                std::pair{L"YOUMU 2000", std::size_t{0}}, std::pair{L"mew v3", std::size_t{1}}};
        for (const auto &[query, wanted] : makers)
        {
            state.SetSearchText(query);
            Require(state.VisibleSongs() == std::vector{wanted}, "A chart's makers are searched.");
        }
        Require(state.VisiblePatternCount(1) == 1, "The found song shows all its charts.");
        state.SetSearchText(L"sariel mew");
        Require(state.VisibleSongs().empty(), "Makers of different songs match no song.");
        state.SetSearchText({});
        Require(song_select::FoldSearchText(L"\xd800" L"A1") == L"\xd800" L"a1", "Broken text is still compared.");

        SongFilter parsed;
        SongFilterDraft draft;
        draft.values = {L" 0 ", L"100", L"120.25", L"150", L"1", L"100", L"", L"", L"", L""};
        Require(ParseSongFilter(draft, parsed) == SongFilterError::None &&
                    parsed.notes.minimum == 0 && parsed.bpm.minimum == 120.25,
                "Integer count and fractional range bounds accept whitespace and inclusive endpoints.");
        Require(FormatSongFilter(parsed).values == std::array<std::wstring, 10>{L"0", L"100", L"120.25", L"150", L"1", L"100", L"", L"", L"", L""},
                "Committed filters round-trip into editable values.");
        for (const auto bad : {L"-1", L"1.5", L"184467440737095516160", L"日本語"})
        {
            draft.values[0] = bad;
            Require(ParseSongFilter(draft, parsed) == SongFilterError::Notes && parsed.notes.minimum == 0,
                    "Invalid count is rejected without mutating the committed filter.");
        }
        draft = {};
        draft.values[2] = L"nan";
        Require(ParseSongFilter(draft, parsed) == SongFilterError::Bpm, "Reject nonfinite BPM.");
        draft.values[2] = L"-1";
        Require(ParseSongFilter(draft, parsed) == SongFilterError::Bpm, "Reject negative BPM.");
        draft = {};
        draft.values[4] = L"0";
        Require(ParseSongFilter(draft, parsed) == SongFilterError::JudgeLevel, "JudgeLevel lower bound is one.");
        draft.values[4] = L"100.01";
        Require(ParseSongFilter(draft, parsed) == SongFilterError::JudgeLevel, "JudgeLevel upper bound is 100.");
        draft = {};
        draft.values[6] = L"inf";
        Require(ParseSongFilter(draft, parsed) == SongFilterError::Difficulty, "Reject infinite difficulty.");
        draft = {};
        draft.values[0] = L"101";
        draft.values[1] = L"100";
        Require(ParseSongFilter(draft, parsed) == SongFilterError::ReversedRange, "Reject reversed bounds.");
        draft = {};
        Require(ParseSongFilter(draft, parsed) == SongFilterError::None && !parsed.IsActive(), "Empty bounds remove restrictions.");
        draft.values[8] = L"-1";
        Require(ParseSongFilter(draft, parsed) == SongFilterError::Length, "Length is a nonnegative number of seconds.");
        draft = {};
        draft.values[9] = L"60";
        draft.values[8] = L"61";
        Require(ParseSongFilter(draft, parsed) == SongFilterError::ReversedRange, "Every range row rejects reversed bounds.");
        TestSongFilterRows();
    }

    void TestSongBaseBpmSort()
    {
        SongSelectionState state;
        SongCatalogEntry fast, slow, multiple, tied, missing, invalid;
        fast.music.names = {"Fast match"};
        slow.music.names = {"Slow match"};
        fast.patterns.resize(1);
        fast.patterns[0].pattern.baseBpm = 240;
        slow.patterns.resize(1);
        slow.patterns[0].pattern.baseBpm = 90.5;
        multiple.patterns.resize(2);
        multiple.patterns[0].pattern.baseBpm = 150;
        multiple.patterns[0].bpmRange = std::pair{1.0, 999.0};
        multiple.patterns[1].pattern.baseBpm = 10;
        tied.patterns.resize(1);
        tied.patterns[0].pattern.baseBpm = 150;
        invalid.patterns.resize(1);
        invalid.patterns[0].pattern.baseBpm = std::numeric_limits<double>::quiet_NaN();
        EditCatalog(state, [&](auto &catalog) { catalog.songs = {fast, slow, multiple, tied, missing, invalid}; });
        state.RebuildVisibleSongs();
        state.SetSort(SongSelectionState::SortMode::BaseBpm);
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{1, 2, 3, 0, 4, 5},
                "Base BPM sorts numerically by the first pattern, keeps ties stable and puts unavailable values last.");
        Require(state.FocusedPosition() == 3,
                "Changing sort preserves the focused song even when its visible position changes.");
        state.SelectVisibleSong(1);
        state.SelectPattern(1);
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{1, 2, 3, 0, 4, 5} &&
                    state.FocusedPosition() == 1,
                "The selected difficulty and BPM range must not change the first-pattern sort key.");
        state.SetSearchText(L"match");
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{1, 0},
                "Search filters compose with BPM sorting without restoring catalog order.");
        EditCatalog(state, [&](auto &catalog) { catalog.songs.clear(); });
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs().empty(), "BPM sorting accepts an empty catalog.");
    }

    void TestSongSearchAndMetadata()
    {
        SongSelectionState state;
        SongCatalogEntry combined, angelOnly, splitFields, boundary, fallback;
        combined.music.names = {"Angel Dream", "天使の夢"};
        combined.music.artists = {"Primary artist", "Alternate creator", "아티스트"};
        combined.music.tags = {"Bright-sky", "音楽", "ÉTÉ"};
        combined.patterns.resize(2);
        combined.patterns[1].pattern.tags = {"practice", "fast"};
        angelOnly.music.names = {"Angel only"};
        splitFields.music.names = {"Dream only"};
        splitFields.music.artists = {"Angel painter"};
        boundary.music.names = {"an"};
        boundary.music.artists = {"gel"};
        fallback.metadataPath = "Fallback Track.ymm";
        EditCatalog(state, [&](auto &catalog) { catalog.songs = {combined, angelOnly, splitFields, boundary, fallback}; });
        const auto search = [&](std::wstring query, const std::vector<std::size_t> &expected)
        {
            state.SetSearchText(std::move(query));
            state.RebuildVisibleSongs();
            Require(state.VisibleSongs() == expected, "Search must AND every word across complete metadata.");
        };
        search(L"angel dream", {0, 2});
        search(L"dream ANGEL", {0, 2});
        search(L"  ANGEL\t dream\r\n", {0, 2});
        search(L"angel", {0, 1, 2}); // Separate fields must not create the word an+gel.
        search(L"dream", {0, 2});
        search(L"ang", {0, 1, 2});
        search(L"angel\u3000dream", {0, 2});
        search(L"angel absent", {});
        search(L"Alternate practice", {0});
        search(L"sky FAST", {0});
        search(L"天使 音楽", {0});
        search(L"아티스트 practice", {0});
        search(L"été", {0});
        Require(state.Catalog().songs.front().patterns.size() == 2,
                "A matching pattern tag filters songs without removing their other patterns.");
        search(L"Fallback track", {4});
        search(L" \t\r\n", {0, 1, 2, 3, 4});
        search(L"", {0, 1, 2, 3, 4});
        EditCatalog(state, [&](auto &catalog) { catalog.songs.clear(); });
        search(L"angel dream", {});
    }

    // Search looks at the chart names as at the chart tags: every spelling, whichever is shown, and the file name of a
    // chart without a name. A song that matches keeps every chart.
    void TestSongSearchChartNames()
    {
        const auto chart = [](const char *name, const char *romanized, const char *file)
        {
            SongCatalogPattern pattern;
            pattern.pattern.name = name;
            pattern.pattern.romanizedName = romanized;
            pattern.patternPath = file;
            return pattern;
        };
        SongCatalogEntry rain, wind, quiet;
        rain.metadataPath = "rain/Music/rain.ymm";
        rain.music.names = {"Rain"};
        rain.patterns = {chart("Futsuu", "", "rain/Chart/1.ymp"), chart("裏譜面", "Ura Oni", "rain/Chart/2.ymp")};
        wind.metadataPath = "wind/Music/wind.ymm";
        wind.music.names = {"Wind"};
        wind.patterns = {chart("Singer // Oni", "", "wind/hidden file.osu")};
        quiet.metadataPath = "quiet/Music/quiet.ymm";
        quiet.music.names = {"Quiet"};
        quiet.patterns = {chart("", "", "quiet/Chart/Nameless One.ymp")};
        SongSelectionState state;
        EditCatalog(state, [&](auto &catalog) { catalog.songs = {rain, wind, quiet}; });
        const auto search = [&state](std::wstring query, const std::vector<std::size_t> &expected)
        {
            state.SetSearchText(std::move(query));
            Require(state.VisibleSongs() == expected, "Search must find songs by their chart names.");
        };
        const auto searchAll = [&]
        {
            search(L"oni", {0, 1});
            search(L"RAIN oni", {0}); // The song's name and the chart's.
            search(L"oni rain", {0});
            search(L"futsuu ura", {0}); // Two charts of one song.
            search(L"裏 rain", {0});
            search(L"singer", {1});
            search(L"rain singer", {});
            search(L"furain", {}); // No word spans two names.
            search(L"nameless quiet", {2});
            search(L"hidden", {}); // The file name counts only for a chart without a name.
            search(L"rain", {0});
        };
        searchAll();
        Require(state.VisiblePatternCount(0) == 2, "A song found by one chart keeps the others.");
        state.SetNotation(TextNotation::Romanized);
        searchAll();
        state.SetNotation(TextNotation::First);
        searchAll();
        // The filter still takes charts away, not the search.
        state.SetSearchText(L"ura");
        EditFilter(state, [](SongFilter &filter) { filter.tag = L"none"; });
        Require(state.VisibleSongs().empty(), "The filter and the search are both asked.");
        state.SetFilter({});
        // Charts that come after the search was typed: a new one of a listed song, a renamed one, a new song.
        search(L"inner", {});
        rain.patterns.push_back(chart("Inner Oni", "", "rain/Chart/3.ymp"));
        state.MergeCatalogProgress({rain});
        Require(state.VisibleSongs() == std::vector<std::size_t>{0} && state.VisiblePatternCount(0) == 3,
                "A chart that comes later is found.");
        rain.patterns.back().pattern.name = "Outer Oni";
        auto fresh = wind;
        fresh.metadataPath = "fresh/Music/fresh.ymm";
        fresh.patterns = {chart("Inner", "", "fresh/a.osu")};
        state.MergeCatalogProgress({rain, fresh});
        Require(state.VisibleSongs() == std::vector<std::size_t>{3}, "A renamed chart is no longer found by its old name.");
        search(L"outer", {0});
    }

    void TestMusicPlayerTransport()
    {
        MusicPlayerState player;
        Require(player.Transport() == MusicTransport::Stopped && player.PositionMicroseconds() == 0 &&
                    !player.DurationMicroseconds(),
                "A player without a song is stopped at the start with no length.");
        player.BeginTrack();
        player.Advance(1.5);
        Require(player.IsPlaying() && player.PositionMicroseconds() == 1'500'000,
                "A new song plays from its start and counts elapsed playback time.");
        player.SetDuration(104'000'000);
        player.Pause();
        player.Advance(10.0);
        Require(player.Transport() == MusicTransport::Paused && player.PositionMicroseconds() == 1'500'000,
                "Pause keeps the position and stops counting.");
        player.TogglePlay();
        Require(player.IsPlaying(), "Play/pause resumes a paused song.");
        player.TogglePlay();
        Require(player.Transport() == MusicTransport::Paused, "Play/pause pauses a playing song.");
        player.Stop();
        Require(player.Transport() == MusicTransport::Stopped && player.PositionMicroseconds() == 0 &&
                    player.DurationMicroseconds() == 104'000'000,
                "Stop rewinds to the start, unlike pause, and keeps the known length.");
        player.Seek(40'000'000);
        Require(player.Transport() == MusicTransport::Paused && player.PositionMicroseconds() == 40'000'000,
                "Seeking a stopped song leaves it paused at the new position.");
        player.Seek(500'000'000);
        Require(player.PositionMicroseconds() < 104'000'000 && player.PositionMicroseconds() >= 103'000'000,
                "A seek past the end lands just before it, where the audio can still start.");
        player.Play();
        player.Advance(60.0);
        Require(player.PositionMicroseconds() == 104'000'000, "Elapsed time never runs past the length.");

        player.BeginTrack();
        Require(player.IsPlaying() && player.PositionMicroseconds() == 0 && !player.DurationMicroseconds(),
                "Another song starts playing from its start with an unknown length.");
        player.Advance(3.0);
        Require(!player.PreviousRestartsTrack(), "Within three seconds the previous key goes to the previous song.");
        player.Advance(0.001);
        Require(player.PreviousRestartsTrack(), "After three seconds the previous key restarts the current song.");
        player.Advance(-1.0);
        Require(player.PositionMicroseconds() == 3'001'000, "A negative frame time never rewinds the song.");
    }

    // A chart's Preview Time in milliseconds is song select's start in microseconds.
    void TestPreviewStartMicroseconds()
    {
        Require(PreviewStartMicroseconds(std::nullopt) == 0 && PreviewStartMicroseconds(0) == 0,
                "Without a Preview Time, or at 0, the preview starts at the beginning.");
        Require(PreviewStartMicroseconds(61'234) == 61'234'000, "Milliseconds become microseconds.");
        Require(PreviewStartMicroseconds(-5) == 0, "A negative time (never parsed) starts at the beginning.");
        Require(PreviewStartMicroseconds(std::numeric_limits<std::int64_t>::max()) ==
                    std::numeric_limits<std::uint64_t>::max() / 1'000 * 1'000,
                "A time too large for microseconds stays the largest one instead of wrapping.");
    }

    void TestMusicPlaylistSteps()
    {
        Require(!StepPlaylist(0, 0, 1) && !StepPlaylist(0, 0, -1), "An empty playlist has no next or previous song.");
        Require(StepPlaylist(3, 0, 1) == 1U && StepPlaylist(3, 2, 1) == 0U, "Next wraps from the last song to the first.");
        Require(StepPlaylist(3, 0, -1) == 2U && StepPlaylist(3, 1, -1) == 0U, "Previous wraps from the first song to the last.");
        Require(StepPlaylist(1, 0, 1) == 0U && StepPlaylist(1, 0, -1) == 0U, "A one-song playlist steps onto itself.");
        Require(StepPlaylist(3, 9, 1) == 0U, "A stale position steps from the last song.");
        Require(StepPlaylist(4, 1, -9) == 0U, "Steps larger than the playlist wrap around.");
        // A song without a background sound has nothing to play: the title player passes over it.
        Require(StepAudiblePlaylist({true, false, false, true}, 0, 1) == 3U &&
                    StepAudiblePlaylist({true, false, false, true}, 3, -1) == 0U,
                "The title player passes over songs without a background sound.");
        Require(StepAudiblePlaylist({false, true, true, false}, 2, 1) == 1U &&
                    StepAudiblePlaylist({false, true, true, false}, 1, -1) == 2U,
                "Passing over silent songs wraps around both ends.");
        Require(StepAudiblePlaylist({false, true, false}, 1, 1) == 1U && StepAudiblePlaylist({false, true}, 0, 1) == 1U,
                "The only sounding song steps onto itself and is reached from a silent one.");
        Require(!StepAudiblePlaylist({}, 0, 1) && !StepAudiblePlaylist({false, false}, 1, -1),
                "With no sounding song the title player does not move.");
        Require(FormatPlayerTime(0) == L"0:00" && FormatPlayerTime(104'999'999) == L"1:44" &&
                    FormatPlayerTime(3'600'000'000) == L"60:00",
                "Player times show whole minutes and two-digit seconds.");

        // The title player and song select follow the focused song; a rescan of the same folder
        // must keep it focused so its audio path, and therefore the sound, stays the same.
        SongSelectionState state;
        SongCatalogEntry first, second, third;
        first.metadataPath = "a/song.ymm";
        first.audioPath = "a/song.ogg";
        second.metadataPath = "b/song.ymm";
        second.audioPath = "b/song.ogg";
        third.metadataPath = "c/song.ymm";
        third.audioPath = "c/song.ogg";
        for (auto *song : {&first, &second, &third})
            song->patterns.resize(1);
        EditCatalog(state, [&](auto &catalog) { catalog.songs = {first, second}; });
        state.RebuildVisibleSongs();
        state.SelectVisibleSong(1);
        std::vector<SongCatalogEntry> rescanned{third, second};
        state.MergeCatalogProgress(rescanned);
        const auto focusedAudio = [&state] {
            return state.Catalog().songs[state.VisibleSongs()[state.FocusedPosition()]].audioPath;
        };
        Require(focusedAudio() == "b/song.ogg", "Rescanned entries keep the focused song while they arrive.");
        SongCatalogLoadResult finished;
        finished.songs = {third, second, first};
        state.FinishCatalog(std::move(finished));
        Require(focusedAudio() == "b/song.ogg" && state.VisibleSongs().size() == 3,
                "A finished rescan in another order keeps the focused song.");
    }

    void TestSceneStateBoundaries()
    {
        SongSelectionState state;
        state.RebuildVisibleSongs();
        state.MoveDifficultyFocus(1);
        state.MoveSongFocus(-1);
        Require(state.VisibleSongs().empty(), "Empty catalogs must remain navigable without a selection.");

        SongCatalogEntry first, second;
        first.music.names = {"Zulu"};
        first.music.artists = {"Artist A"};
        first.patterns.resize(2);
        second.music.names = {"Alpha"};
        second.music.artists = {"Artist B"};
        second.patterns.resize(1);
        EditCatalog(state, [&](auto &catalog) { catalog.songs = {first, second}; });
        state.RebuildVisibleSongs();
        state.MoveDifficultyFocus(1);
        Require(state.FocusedPosition() == 0 && state.PatternIndex() == 1,
                "Down first moves inside the expanded song.");
        state.MoveDifficultyFocus(1);
        Require(state.FocusedPosition() == 1 && state.PatternIndex() == 0,
                "Down at the final difficulty selects the next song's first difficulty.");
        state.MoveDifficultyFocus(-1);
        Require(state.FocusedPosition() == 0 && state.PatternIndex() == 1,
                "Up at the first difficulty selects the previous song's last difficulty.");
        state.MoveDifficultyFocus(-1);
        state.SetSort(SongSelectionState::SortMode::Title);
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{1, 0} && state.FocusedPosition() == 1,
                "Sorting changes display order but keeps focus on the same catalog entry.");
        state.SetSearchText(L"artist b");
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{1} && state.PatternIndex() == 0,
                "Search is case-insensitive and resets difficulty safely.");
        state.MoveSongFocus(20);
        Require(state.FocusedPosition() == 0, "Song focus clamps to the filtered list.");

        GameplayLaunchStore store;
        auto prepared = std::make_unique<PlaySession>();
        auto *identity = prepared.get();
        store.SetValidated({"validated.ymp", {}, "music.mp3", "Taiko"}, std::move(prepared));
        auto transferred = store.TakeValidatedSession();
        Require(transferred.get() == identity && !store.TakeValidatedSession(),
                "A validated play session must transfer ownership once without reparsing.");
        // An auto play takes the same way in and leaves no session for a player.
        const GameplayLaunchRequest request{"validated.ymp", {}, "music.mp3", "Taiko"};
        const auto autoPlay = [] {
            return PreparedPlay{ReplayLaunch{{{}, std::make_unique<PlaySession>()}, "Replay.autoPlay", nullptr, {}, false}};
        };
        store.SetValidated(request, autoPlay());
        Require(!store.TakeValidatedSession() && store.Snapshot().patternPath == "validated.ymp",
                "An auto play has its own session.");
        const auto replay = store.TakeReplay();
        Require(replay && replay->tagKey == "Replay.autoPlay" && !store.TakeReplay(), "It is taken once.");
        store.SetValidated(request, autoPlay());
        store.SetValidated(request, std::make_unique<PlaySession>());
        Require(!store.TakeReplay() && store.TakeValidatedSession(), "A player's play after it drops what was not taken.");
        store.SetValidated(request, autoPlay());
        store.Set(request);
        Require(!store.TakeReplay(), "So does any other launch.");
        GameplayLaunchRequest firstLaunch{"first.ymp", {}, "first.mp3", "Taiko", L"Played title", L"Played creator"};
        firstLaunch.songArtist = L"Played artist";
        store.Set(firstLaunch);
        auto playing = store.Snapshot();
        store.Set({"second.ymp", "second.yme", "second.mp3", "Taiko"});
        playing.musicPath = "local.mp3";
        Require(playing.patternPath == "first.ymp" && store.Snapshot().musicPath == "second.mp3",
                "An active session and a later selection must own independent launch values.");
        Require(playing.songTitle == L"Played title" && playing.patternCreator == L"Played creator" &&
                playing.songArtist == L"Played artist",
                "Result display metadata must belong to the played selection snapshot.");
        Require(store.Snapshot().songTitle.empty() && store.Snapshot().songArtist.empty(),
                "Result display metadata must belong to the played selection snapshot.");
        playing.Clear();
        Require(!playing.IsValid() && playing.songTitle.empty() && playing.patternCreator.empty(),
                "Clearing a launch must also clear result display metadata.");
        Require(playing.songArtist.empty(), "Clearing a launch must also clear result display metadata.");

        for (const auto &tool : Tools)
            Require(FindTaikoNote(static_cast<int>(tool.note)) != nullptr,
                    "Every editor note tool must refer to a known persisted note definition.");
        const auto *katBuzz = Find(18);
        Require(katBuzz && katBuzz->note == TaikoNoteType::Buzz &&
                    ExtraData(*katBuzz) == std::vector<std::string>{"Action=Kat", "TickDivision=16"},
                "Kat Buzz's editor ID must serialize as Buzz plus its action, not as a new YMP ID.");
        Require(TaikoVisual(TaikoNoteType::BigTickRoll) == NoteVisualKind::BigRoll &&
                    TaikoVisual(TaikoNoteType::Buzz, TaikoAction::Kat) ==
                        NoteVisualKind::KatBuzz,
                "Typed presentation must preserve the large roll and Kat Buzz appearances.");
    }
    // The shown notation decides the name and artist order; search covers every notation.
    // Every change that decides which songs are listed lists them again by itself.
    void TestSongSelectionRelists()
    {
        SongSelectionState state;
        SongCatalogEntry quick, slow;
        quick.metadataPath = "quick/Music/quick.ymm";
        quick.music.names = {"B quick"};
        quick.patterns.resize(1);
        quick.patterns[0].pattern.baseBpm = 200;
        slow.metadataPath = "slow/Music/slow.ymm";
        slow.music.names = {"A slow"};
        slow.patterns.resize(2);
        slow.patterns[0].pattern.baseBpm = 90;
        slow.patterns[1].pattern.baseBpm = 95;
        SongCatalogLoadResult catalog;
        catalog.songs = {quick, slow};
        state.FinishCatalog(std::move(catalog));
        Require(state.VisibleSongs().size() == 2 && !state.CatalogLoading(), "A finished catalog is listed at once.");
        state.SetSort(SongSelectionState::SortMode::Title);
        Require(state.VisibleSongs() == std::vector<std::size_t>{1, 0}, "A new sort order is listed at once.");
        state.SetSort(SongSelectionState::SortMode::BaseBpm);
        const auto byBpm = state.VisibleSongs();
        Require(byBpm == std::vector<std::size_t>{1, 0}, "The slower song comes first by BPM.");

        state.SelectVisibleSong(0);
        state.SelectPattern(1);
        Require(state.FocusedSong() == &state.Catalog().songs[1] &&
                    state.SelectedPattern() == &state.Catalog().songs[1].patterns[1],
                "The focus names the song and chart of the catalog.");
        state.SetSearchText(L"quick");
        Require(state.VisibleSongs() == std::vector<std::size_t>{0}, "A search is listed at once.");
        state.ClampSelection();
        Require(state.FocusedSong() == &state.Catalog().songs[0] && state.SelectedPattern() != nullptr,
                "The focus moves to a song that is still listed.");
        state.SetSearchText(L"nothing has this name");
        Require(state.VisibleSongs().empty() && state.FocusedSong() == nullptr, "An empty list focuses no song.");
        Require(state.SelectedPattern() == nullptr, "An empty list selects no chart.");
        state.SetSearchText({});
        Require(state.VisibleSongs().size() == 2, "Clearing the search lists every song again.");
        SongFilter filter;
        filter.bpm.minimum = 150;
        state.SetFilter(filter);
        Require(state.VisibleSongs() == std::vector<std::size_t>{0}, "A filter is listed at once.");
        state.SetFilter({});
        Require(state.VisibleSongs() == byBpm, "Removing the filter lists the songs in the same order as before.");
    }

    void TestSongSelectionNotation()
    {
        using namespace song_select;
        SongCatalogEntry kana, latin;
        kana.metadataPath = "kana/Music/kana.ymm";
        kana.music.names = {"\xE3\x82\xAA\xE3\x83\xA2\xE3\x82\xA4"}; // Sorts after every Latin title.
        kana.music.romanizedName = "Aaa";
        kana.music.artists = {"\xE6\x9F\x8A"};
        kana.music.romanizedArtist = "Zed";
        kana.patterns.resize(1);
        kana.patterns[0].pattern.name = "\xE3\x82\xBD";
        kana.patterns[0].pattern.romanizedName = "Soflan";
        kana.patterns[0].pattern.makers = {PatternMaker{"\xE9\xAD\x82"}, PatternMaker{"Guest"}};
        latin.metadataPath = "latin/Music/latin.ymm";
        latin.music.names = {"Middle"};
        latin.music.artists = {"Artist"};
        latin.patterns.resize(1);
        latin.patterns[0].pattern.name = "Oni";
        latin.patterns[0].pattern.makers = {PatternMaker{"Maker"}};

        using enum TextNotation;
        Require(SongTitle(kana, First) == L"\u30AA\u30E2\u30A4" && SongTitle(kana, Romanized) == L"Aaa" &&
                SongArtist(kana, Romanized) == L"Zed",
                "Song texts follow the chosen notation; Roman text needs no romanized line.");
        Require(SongTitle(latin, Romanized) == L"Middle",
                "Song texts follow the chosen notation; Roman text needs no romanized line.");
        Require(PatternName(kana.patterns[0], Romanized) == L"Soflan" && PatternName(kana.patterns[0], First) == L"\u30BD" &&
                    MakerName(latin.patterns[0], Romanized) == L"Maker",
                "Chart names follow the same rule.");
        // Makers are different people, so another maker never stands in for the first one's romanization.
        Require(MakerName(kana.patterns[0], Romanized) == L"\u9B42" && MakerName(kana.patterns[0], First) == L"\u9B42",
                "Without a romanized line the representative maker is shown as written.");
        kana.patterns[0].pattern.makers[0].romanized = "Tamashii";
        Require(MakerName(kana.patterns[0], Romanized) == L"Tamashii" && MakerName(kana.patterns[0], First) == L"\u9B42",
                "The maker's own romanized name replaces the representative maker.");
        // The tooltip names everybody once in the chosen notation; who has no romanized name stays as written.
        kana.patterns[0].pattern.makers.push_back({"\xE5\xB9\xBD", "Yuu"});
        kana.patterns[0].pattern.makers.push_back({});
        Require(AllMakers(kana.patterns[0], Romanized) == L"Tamashii \u00B7 Guest \u00B7 Yuu" &&
                    AllMakers(kana.patterns[0], First) == L"\u9B42 \u00B7 Guest \u00B7 \u5E7D" &&
                    AllMakers(SongCatalogPattern{}, First).empty(),
                "The makers' tooltip follows the chosen notation.");
        SongCatalogEntry unnamed;
        unnamed.metadataPath = "x/Music/file name.ymm";
        Require(SongTitle(unnamed, Romanized) == L"file name" && SongArtist(unnamed, Romanized) == L"\u2014" &&
                    ArtistName(unnamed, First).empty(),
                "A song without names still shows its file name and a dash for the artist.");
        Require(AllNames({"", "A", "R", "B"}, "R") == L"A \u00B7 R \u00B7 B" && AllNames({"R"}, "R") == L"R",
                "The romanized line follows the first notation and is named once.");
        Require(AllNames({"A", "B"}, {}) == L"A \u00B7 B" && AllNames({}, "R") == L"R",
                "A block without a romanized line or without notations lists what it has.");
        Require(AllNames(kana.music.names, kana.music.romanizedName) == L"\u30AA\u30E2\u30A4 \u00B7 Aaa" &&
                    NameCount(kana.music.names, kana.music.romanizedName) == 2 &&
                    NameCount(latin.music.names, latin.music.romanizedName) == 1,
                "Tooltips list the romanized line after the first notation.");

        SongSelectionState state;
        EditCatalog(state, [&](auto &catalog) { catalog.songs = {latin, kana}; });
        state.SetSort(SongSelectionState::SortMode::Title);
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{0, 1}, "First notation: the kana title sorts last.");
        state.SetNotation(Romanized);
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{1, 0}, "Romanized: the same song sorts by its romanized title.");
        state.SetSort(SongSelectionState::SortMode::Artist);
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{0, 1}, "Artist order follows the romanized artist.");
        state.SetNotation(First);
        state.SetSearchText(L"aaa zed");
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{1},
                "Romanized lines are searched even while the first notation is shown.");
    }

    namespace
    {
        // One song of a large library: a Korean name with a romanized line, an artist and a tag that other songs
        // share, and four charts with their own tags.
        SongCatalogEntry ScaleSong(const std::size_t index)
        {
            const auto number = std::to_string(index);
            SongCatalogEntry song;
            song.metadataPath = std::filesystem::path("scale") / number / "Music" / "song.ymm";
            song.music.names = {"\xEB\x85\xB8\xEB\x9E\x98 " + number}; // "노래 N"
            song.music.romanizedName = "Song " + number;
            song.music.artists = {"Artist " + std::to_string(index % 97)};
            song.music.tags = {"tag" + std::to_string(index % 13)};
            song.patterns.resize(4);
            for (std::size_t chart = 0; chart < song.patterns.size(); ++chart)
            {
                auto &pattern = song.patterns[chart];
                pattern.patternPath = std::filesystem::path("scale") / number / "Chart" / (std::to_string(chart) + ".ymp");
                pattern.pattern.name = "Level " + std::to_string(chart);
                pattern.pattern.tags = {"chart" + std::to_string(chart)};
                pattern.pattern.baseBpm = 100.0 + static_cast<double>(index % 50);
            }
            return song;
        }
        std::vector<SongCatalogEntry> ScaleSongs(const std::size_t count)
        {
            std::vector<SongCatalogEntry> songs;
            songs.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
                songs.push_back(ScaleSong(index));
            return songs;
        }
        double MillisecondsSince(const std::chrono::steady_clock::time_point begin)
        {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        }
        // A first scan of count songs that come batch at a time while the list is sorted by title and searched; the
        // list it ends with and the milliseconds its merges took.
        std::pair<std::vector<std::size_t>, double> ScanInBatches(const std::size_t count, const std::size_t batch)
        {
            SongSelectionState state;
            state.SetSort(SongSelectionState::SortMode::Title);
            state.SetSearchText(L"song");
            state.SetCatalogLoading(true);
            auto songs = ScaleSongs(count);
            const auto begin = std::chrono::steady_clock::now();
            for (std::size_t first = 0; first < songs.size(); first += batch)
            {
                const auto from = songs.begin() + static_cast<std::ptrdiff_t>(first);
                const auto to = songs.begin() + static_cast<std::ptrdiff_t>(std::min(first + batch, songs.size()));
                state.MergeCatalogProgress({std::make_move_iterator(from), std::make_move_iterator(to)});
            }
            return {state.VisibleSongs(), MillisecondsSince(begin)};
        }
    } // namespace

    // A large library through song select's list: a first scan in small batches, typed searches and the tag row, each
    // timed (printed: twice the songs should take about twice the time) and listing what the whole catalog lists. The
    // texts the list compares follow the catalog: a chart a batch changes, a song a new catalog renames.
    void TestSongSelectionScale()
    {
        for (const std::size_t count : {1000U, 2000U, 4000U})
        {
            const auto [visible, milliseconds] = ScanInBatches(count, 10);
            std::cout << "perf: first scan of " << count << " songs in batches of 10: " << milliseconds << " ms\n";
            SongSelectionState whole;
            whole.SetSort(SongSelectionState::SortMode::Title);
            whole.SetSearchText(L"song");
            SongCatalogLoadResult catalog;
            catalog.songs = ScaleSongs(count);
            whole.FinishCatalog(std::move(catalog));
            Require(visible == whole.VisibleSongs() && visible.size() == count,
                    "A scan in batches lists what the whole catalog lists, in the same order.");
        }
        SongSelectionState state;
        SongCatalogLoadResult catalog;
        catalog.songs = ScaleSongs(5000);
        state.FinishCatalog(std::move(catalog));
        state.SetSort(SongSelectionState::SortMode::Title);
        auto begin = std::chrono::steady_clock::now();
        std::wstring typed;
        for (const wchar_t letter : std::wstring_view(L"song 4999"))
        {
            typed += letter;
            state.SetSearchText(typed);
        }
        std::cout << "perf: 9 keystrokes over 5000 songs: " << MillisecondsSince(begin) << " ms\n";
        Require(state.VisibleSongs() == std::vector<std::size_t>{4999}, "Typing narrows the list to the one song.");
        state.SetSearchText({});
        begin = std::chrono::steady_clock::now();
        EditFilter(state, [](SongFilter &filter) { filter.tag = L"TAG7"; });
        std::cout << "perf: tag row over 5000 songs: " << MillisecondsSince(begin) << " ms\n";
        Require(state.VisibleSongs().size() == 385 && state.VisiblePatternCount(7) == 4,
                "A song tag keeps every chart of the 385 songs that have it.");
        EditFilter(state, [](SongFilter &filter) { filter.tag = L"chart2"; });
        Require(state.VisibleSongs().size() == 5000 && state.VisiblePatternCount(0) == 1,
                "A chart tag keeps that chart of every song.");
        // A scan batch that changes a listed song's chart gives the tag row the chart's new tag.
        EditFilter(state, [](SongFilter &filter) { filter.tag = L"fresh"; });
        Require(state.VisibleSongs().empty(), "No chart has the new tag yet.");
        auto changed = ScaleSong(42);
        changed.patterns.resize(1);
        changed.patterns[0].pattern.tags = {"Fresh"};
        state.MergeCatalogProgress({changed});
        Require(state.VisibleSongs() == std::vector<std::size_t>{42} && state.VisiblePatternCount(42) == 1,
                "A chart a scan batch changes is filtered by its new tag.");
        // A new catalog that renames a song is searched by the new name, and no longer by the old one.
        state.SetFilter({});
        SongCatalogLoadResult renamed;
        renamed.songs = ScaleSongs(5000);
        renamed.songs[42].music.romanizedName = "Renamed";
        state.FinishCatalog(std::move(renamed));
        state.SetSearchText(L"renamed");
        Require(state.VisibleSongs() == std::vector<std::size_t>{42}, "A renamed song is found by its new name.");
        state.SetSearchText(L"song 42");
        const auto &found = state.VisibleSongs();
        Require(std::ranges::find(found, 42U) == found.end() && std::ranges::find(found, 420U) != found.end(),
                "A renamed song is no longer found by its old name; the others still are.");
    }
} // namespace tests

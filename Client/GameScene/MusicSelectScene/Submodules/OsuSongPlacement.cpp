#include "OsuSongPlacement.h"
#include "Catalog/ChartHash.h"
#include "Catalog/SongLayout.h"
#include "Model/Submodules/NotationText.h"
#include "Parsing/ChartParser.h"
#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace
{
    namespace fs = std::filesystem;

    [[noreturn]] void Fail(const std::string &message)
    {
        throw std::runtime_error(message);
    }
    std::string Utf8(const fs::path &path)
    {
        const auto text = path.generic_u8string();
        return {reinterpret_cast<const char *>(text.data()), text.size()};
    }
    fs::path FromUtf8(const std::string_view text)
    {
        return fs::path(std::u8string(reinterpret_cast<const char8_t *>(text.data()), text.size()));
    }
    bool IsInside(const fs::path &child, const fs::path &parent)
    {
        const auto relative = child.lexically_relative(parent);
        if (relative.empty() || relative == "." || relative.is_absolute())
            return false;
        return std::ranges::none_of(relative, [](const auto &part) { return part == ".."; });
    }
    bool SameContents(const fs::path &left, const fs::path &right)
    {
        if (fs::file_size(left) != fs::file_size(right))
            return false;
        std::ifstream a(left, std::ios::binary), b(right, std::ios::binary);
        if (!a || !b)
            Fail("Cannot compare file contents: " + Utf8(left));
        std::vector<char> x(65536), y(65536);
        do
        {
            a.read(x.data(), static_cast<std::streamsize>(x.size()));
            b.read(y.data(), static_cast<std::streamsize>(y.size()));
            if (a.bad() || b.bad())
                Fail("File content comparison failed: " + Utf8(left));
            if (a.gcount() != b.gcount() || !std::equal(x.begin(), x.begin() + a.gcount(), y.begin()))
                return false;
        } while (a.gcount() != 0);
        return true;
    }
    std::string ReadText(const fs::path &path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
            Fail("Cannot read converted file: " + Utf8(path));
        return {std::istreambuf_iterator<char>{file}, {}};
    }
    void WriteText(const fs::path &path, const std::string_view text)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.close();
        if (!file)
            Fail("Cannot write staged file: " + Utf8(path));
    }
    // Replaces the value of the first "<key>: value" line and keeps every other byte.
    std::string WithHeaderValue(const std::string &text, const std::string_view key, const std::string_view value)
    {
        const std::string prefix = std::string(key) + ":";
        for (std::size_t line = 0; line < text.size();)
        {
            const auto newline = text.find('\n', line);
            const auto end = newline == std::string::npos ? text.size() : newline;
            if (text.compare(line, prefix.size(), prefix) == 0)
            {
                const auto contentEnd = end > line && text[end - 1] == '\r' ? end - 1 : end;
                return text.substr(0, line) + prefix + " " + std::string(value) + text.substr(contentEnd);
            }
            line = end + 1;
        }
        Fail("Converted file has no " + std::string(key) + " line.");
    }

    // Exclusive for one Songs root across processes. CREATE_NEW never opens a user's own file,
    // and the OS deletes the marker when the handle closes, even if the process is killed.
    class SongsImportLock final
    {
      public:
        // The lock, or why it cannot be taken: another import holds it, or its path is occupied.
        [[nodiscard]] static std::variant<SongsImportLock, std::string> Take(const fs::path &songsRoot)
        {
            fs::create_directories(songsRoot);
            const auto path = songsRoot / L".osu-import.lock";
            const HANDLE handle =
                ::CreateFileW(path.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
            if (handle == INVALID_HANDLE_VALUE)
                return "Another import into this Songs folder is running, or its lock path is occupied (Windows error " +
                       std::to_string(::GetLastError()) + "): " + Utf8(path);
            return SongsImportLock(handle);
        }
        ~SongsImportLock()
        {
            if (handle_ != INVALID_HANDLE_VALUE)
                ::CloseHandle(handle_);
        }
        // Moving hands the handle over; only the last owner closes it.
        SongsImportLock(SongsImportLock &&other) noexcept : handle_(std::exchange(other.handle_, INVALID_HANDLE_VALUE))
        {
        }
        SongsImportLock(const SongsImportLock &) = delete;
        SongsImportLock &operator=(const SongsImportLock &) = delete;
        SongsImportLock &operator=(SongsImportLock &&) = delete;

      private:
        explicit SongsImportLock(const HANDLE handle) noexcept : handle_(handle)
        {
        }
        HANDLE handle_{INVALID_HANDLE_VALUE};
    };

    // A private folder beside Songs (same volume), so the live catalog never sees half-written files.
    class StagingFolder final
    {
      public:
        explicit StagingFolder(const fs::path &parent)
        {
            const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
            for (int retry = 0; retry < 100; ++retry)
            {
                path = parent / (L".osu-import-" + std::to_wstring(nonce) + L"-" + std::to_wstring(retry) + L".tmp");
                if (fs::create_directory(path))
                    return;
            }
            Fail("Cannot create a private staging folder beside Songs.");
        }
        ~StagingFolder()
        {
            std::error_code ignored;
            fs::remove_all(path, ignored);
        }
        StagingFolder(const StagingFolder &) = delete;
        StagingFolder &operator=(const StagingFolder &) = delete;
        fs::path path;
    };

    // The background of one chart on its way into <song folder>/BG. An image with the same name
    // and the same bytes is reused; different bytes are a conflict. Until Commit, the destructor
    // removes the file and the folders this object created, and nothing else.
    class StagedBackground final
    {
      public:
        StagedBackground() = default;
        // Copies the chart's background, if it has one, into the stage. Why it cannot go into the song: the image
        // is missing or outside the osu! song folder, or a different image already has its name.
        [[nodiscard]] std::optional<std::string> Stage(const ConvertedOsuChart &chart, const fs::path &songFolder,
                                                       const fs::path &stage)
        {
            const auto &relative = chart.pattern.backgroundFile;
            if (relative.empty())
                return std::nullopt;
            const auto sourceRoot = fs::canonical(chart.sourceFolder);
            const auto source = fs::weakly_canonical(sourceRoot / relative);
            if (!IsInside(source, sourceRoot) || !fs::is_regular_file(source))
                return "Background image is missing or lies outside the osu! song folder: " + Utf8(relative);
            name_ = relative.filename();
            destination_ = songFolder / SongLayout::BackgroundFolder / name_;
            staged_ = stage / L"background.tmp";
            fs::copy_file(source, staged_, fs::copy_options::none);
            const auto existing = Existing();
            if (existing == Match::Different)
                return DifferentImage();
            reused_ = existing == Match::Same;
            return std::nullopt;
        }
        ~StagedBackground()
        {
            if (committed_)
                return;
            std::error_code ignored;
            if (published_)
                fs::remove(destination_, ignored);
            for (auto folder = created_.rbegin(); folder != created_.rend(); ++folder)
                fs::remove(*folder, ignored);
        }
        StagedBackground(const StagedBackground &) = delete;
        StagedBackground &operator=(const StagedBackground &) = delete;
        // File name inside the song's BG folder; empty when the chart has no background.
        [[nodiscard]] const fs::path &Name() const noexcept
        {
            return name_;
        }
        // Why the image cannot go in: a different one took its name meanwhile. A move that fails otherwise throws.
        [[nodiscard]] std::optional<std::string> Publish()
        {
            if (name_.empty() || reused_)
                return std::nullopt;
            CreateParents();
            // Same-volume move that never replaces a file another import created meanwhile.
            if (::MoveFileExW(staged_.c_str(), destination_.c_str(), 0))
            {
                published_ = true;
                return std::nullopt;
            }
            const auto code = ::GetLastError();
            const bool occupied = code == ERROR_ALREADY_EXISTS || code == ERROR_FILE_EXISTS;
            const auto existing = occupied ? Existing() : Match::Absent;
            if (existing == Match::Different)
                return DifferentImage();
            if (existing == Match::Absent)
                Fail("Cannot publish the background image (Windows error " + std::to_string(code) + ").");
            reused_ = true;
            return std::nullopt;
        }
        void Commit() noexcept
        {
            committed_ = true;
        }

      private:
        // What already has the destination's name: nothing, this image, or something else.
        enum class Match
        {
            Absent,
            Same,
            Different
        };
        [[nodiscard]] Match Existing() const
        {
            if (!fs::exists(destination_))
                return Match::Absent;
            if (!fs::is_regular_file(destination_) || !SameContents(staged_, destination_))
                return Match::Different;
            return Match::Same;
        }
        [[nodiscard]] std::string DifferentImage() const
        {
            return "A different background image already has this name: " + Utf8(destination_);
        }
        void CreateParents()
        {
            std::vector<fs::path> missing;
            for (auto parent = destination_.parent_path(); !fs::exists(parent); parent = parent.parent_path())
                missing.push_back(parent);
            for (auto folder = missing.rbegin(); folder != missing.rend(); ++folder)
                if (fs::create_directory(*folder))
                    created_.push_back(*folder);
        }
        fs::path name_, destination_, staged_;
        std::vector<fs::path> created_;
        bool published_{}, reused_{}, committed_{};
    };

    // The chart's audio, or why it cannot be used: it is missing or outside the osu! song folder.
    std::variant<fs::path, std::string> SourceAudio(const ConvertedOsuChart &chart)
    {
        const auto sourceRoot = fs::canonical(chart.sourceFolder);
        auto audio = fs::weakly_canonical(sourceRoot / chart.music.audioFile);
        if (!IsInside(audio, sourceRoot) || !fs::is_regular_file(audio))
            return "Audio file is missing or lies outside the osu! song folder: " + Utf8(chart.music.audioFile);
        return audio;
    }
    // The YMM of a song folder that already holds byte-identical audio; none for a new song. The folder a new song
    // would take is looked at first; any other song folder (older names, another Title, folders made by hand) with
    // the same audio is joined too. Why not, when the folder to take holds something else.
    std::variant<std::optional<fs::path>, std::string> FindSharedMusic(const fs::path &root, const fs::path &audio,
                                                                       const fs::path &newFolder)
    {
        const auto matches = [&](const fs::path &ymm) {
            const auto music = ChartParser{}.ParseMusicFile(ymm);
            if (!music.Succeeded())
                return false;
            const auto existing = fs::weakly_canonical(ymm.parent_path() / music.document.audioFile);
            return IsInside(existing, root) && fs::is_regular_file(existing) && SameContents(audio, existing);
        };
        // A song folder without a Music folder (for example only a BG) still accepts new music. Other audio
        // under this name only gets there by hand; it is reported, never replaced.
        if (fs::exists(newFolder / SongLayout::MusicFolder))
        {
            const auto existing = SongLayout::FindMusicMetadata(newFolder);
            const auto *const path = std::get_if<fs::path>(&existing);
            if (path == nullptr || !matches(*path))
                return "The song folder named after this audio's SHA-256 holds other audio or invalid metadata: " +
                       Utf8(newFolder);
            return *path;
        }
        std::vector<fs::path> candidates;
        std::error_code error;
        for (fs::directory_iterator entry(root, error), end; !error && entry != end; entry.increment(error))
        {
            if (!entry->is_directory())
                continue;
            const auto music = SongLayout::FindMusicMetadata(entry->path());
            if (const auto *const path = std::get_if<fs::path>(&music))
                candidates.push_back(*path);
        }
        std::ranges::sort(candidates);
        const auto shared = std::ranges::find_if(candidates, matches);
        if (shared == candidates.end())
            return std::nullopt;
        return *shared;
    }
    // Lengths count UTF-16 units, as Windows does. Without long-path support Windows creates folders up to 247
    // characters (CreateDirectory: under 248) and opens files up to 259. An import shortens its file names to stay
    // inside instead of turning long paths on (user decision 2026-11-23, for compatibility).
    constexpr std::size_t FolderLimit = 247, FileLimit = 259;
    constexpr std::size_t ExtensionPart = 4; // ".ymm", ".ymp", ".yme"
    constexpr std::wstring_view Ellipsis = L"..."; // Three dots (user decision 2026-11-23).
    constexpr std::size_t FolderTitleCharacters = 4; // Title characters before the hash (user decision 2026-12-03).
    std::size_t Room(const std::size_t limit, const std::size_t used)
    {
        return limit - (std::min)(limit, used);
    }
    // The text cut to at most `length` UTF-16 units, ending in "...". A surrogate pair is never split, and spaces
    // and dots before the "..." go. Unchanged when it fits; empty when not even one character fits.
    std::wstring Shortened(const std::wstring &text, const std::size_t length)
    {
        if (text.size() <= length)
            return text;
        if (length <= Ellipsis.size())
            return {};
        auto kept = text.substr(0, length - Ellipsis.size());
        if (IS_HIGH_SURROGATE(kept.back()))
            kept.pop_back();
        while (!kept.empty() && (kept.back() == L' ' || kept.back() == L'.'))
            kept.pop_back();
        return kept.empty() ? std::wstring{} : kept + std::wstring(Ellipsis);
    }
    // The first `count` characters of the text. A surrogate pair is one character and is never split.
    std::wstring Leading(const std::wstring &text, const std::size_t count)
    {
        std::size_t end{};
        for (std::size_t taken = 0; taken < count && end < text.size(); ++taken)
            end += IS_HIGH_SURROGATE(text[end]) && end + 1 < text.size() ? 2 : 1;
        return text.substr(0, end);
    }
    // The chart file stem, Title [Version], in at most `length` characters: the Title gives way first, down to one
    // character and "...", then the version inside the brackets. Empty when even that does not fit.
    std::wstring ChartStem(const std::wstring &title, const std::wstring &version, const std::size_t length)
    {
        const auto bracketed = [](const std::wstring &text) { return L" [" + text + L"]"; };
        if (title.size() + bracketed(version).size() <= length)
            return title + bracketed(version);
        const auto shortTitle = Shortened(title, Room(length, bracketed(version).size()));
        if (!shortTitle.empty())
            return shortTitle + bracketed(version);
        const auto leastTitle = Shortened(title, Ellipsis.size() + 1);
        const auto shortVersion = Shortened(version, Room(length, leastTitle.size() + bracketed({}).size()));
        if (leastTitle.empty() || shortVersion.empty())
            return {};
        return leastTitle + bracketed(shortVersion);
    }
    // What shortening cannot fix (a long chart set folder or background name, a long Songs path) is refused
    // before anything is written. The chart set folder moves into place whole, so a longer file inside it would
    // land where the game cannot open it.
    std::optional<std::string> LongPathProblem(const fs::path &path, const bool folder)
    {
        const std::size_t limit = folder ? FolderLimit : FileLimit;
        if (path.native().size() <= limit)
            return std::nullopt;
        return "This path would be " + std::to_string(path.native().size()) + " characters; Windows allows " +
               std::to_string(limit) + (folder ? " for a folder: " : " for a file: ") + Utf8(path);
    }
    // Every folder and file this placement would create; the first that is too long is the problem.
    std::optional<std::string> LongPathsProblem(const OsuPlacement &plan, const fs::path &background)
    {
        std::vector<std::pair<fs::path, bool>> paths{
            {plan.patternFile.parent_path(), true}, {plan.patternFile, false}, {plan.effectFile, false}};
        if (plan.newSong)
        {
            paths.emplace_back(plan.musicFile.parent_path(), true);
            paths.emplace_back(plan.musicFile, false);
            paths.emplace_back(plan.musicFile.parent_path() / plan.audioName, false);
        }
        if (!background.empty())
        {
            paths.emplace_back(plan.songFolder / SongLayout::BackgroundFolder, true);
            paths.emplace_back(plan.songFolder / SongLayout::BackgroundFolder / background, false);
        }
        for (const auto &[path, folder] : paths)
            if (auto problem = LongPathProblem(path, folder))
                return problem;
        return std::nullopt;
    }
    // root is canonical. Why not, when the chart can never be placed; an existing chart set is reported in the plan.
    std::variant<OsuPlacement, std::string> Resolve(const fs::path &root, const ConvertedOsuChart &chart)
    {
        OsuPlacement plan;
        auto source = SourceAudio(chart);
        if (auto *problem = std::get_if<std::string>(&source))
            return std::move(*problem);
        const auto audio = std::get<fs::path>(std::move(source));
        // The files inside are named by the Title in romanized notation, by the same rule the screens use
        // (user decision 2026-11-23).
        const auto &music = chart.music;
        const auto title =
            FromUtf8(SongLayout::NamePart(NotationText(music.names, music.romanizedName, TextNotation::Romanized)))
                .native();
        const std::string_view maker =
            chart.pattern.makers.empty() ? std::string_view{} : std::string_view{chart.pattern.makers.front()};
        // A new song folder is named by the start of its Title, for people, and its audio: the SHA-256 of the bytes,
        // all 64 digits, never shortened (user decisions 2026-11-23, 2026-12-03). Other audio with the same title
        // gets a folder of its own; nothing reads the name back.
        const auto newFolder =
            root / (Leading(title, FolderTitleCharacters) + FromUtf8(AudioFileHash(audio)).native());
        auto found = FindSharedMusic(root, audio, newFolder);
        if (auto *problem = std::get_if<std::string>(&found))
            return std::move(*problem);
        const auto shared = std::get<std::optional<fs::path>>(std::move(found));
        plan.newSong = !shared;
        // A shared YMM lies in its song folder's Music folder: that is where it was found.
        plan.songFolder = shared ? SongLayout::SongFolderOfMusic(*shared).value() : newFolder;
        // The YMM and the audio take the Title, shortened when the path would pass the file limit.
        const auto extension = audio.extension().native();
        const auto musicFolder = plan.songFolder / SongLayout::MusicFolder;
        const auto musicName = Shortened(
            title, Room(FileLimit, musicFolder.native().size() + 1 + (std::max)(ExtensionPart, extension.size())));
        plan.audioName = musicName + extension;
        plan.musicFile = shared ? *shared : musicFolder / (musicName + L".ymm");
        // The chart pair takes Title [Version], shortened to fit. Its chart set folder keeps the full Creator -
        // Version: shortened, two versions that differ only at the end would share one folder, and the second
        // would pass for already imported.
        const auto chartSetPath =
            plan.songFolder / SongLayout::ChartFolder / SongLayout::FolderName(maker, chart.pattern.name);
        const auto stem = ChartStem(title, FromUtf8(SongLayout::NamePart(chart.pattern.name)).native(),
                                    Room(FileLimit, chartSetPath.native().size() + 1 + ExtensionPart));
        const auto placeChart = [&](const fs::path &chartSet) {
            plan.patternFile = chartSet / (stem + L".ymp");
            plan.effectFile = chartSet / (stem + L".yme");
        };
        // Lengths first: Windows cannot resolve a longer path either.
        placeChart(chartSetPath);
        if (auto problem = LongPathsProblem(plan, chart.pattern.backgroundFile.filename()))
            return std::move(*problem);
        const bool unnamed = stem.empty() || (plan.newSong && musicName.empty());
        if (unnamed)
            return "Even shortened, this chart's file names do not fit within Windows' path limit: " +
                   Utf8(chartSetPath);
        const auto chartSet = fs::weakly_canonical(plan.patternFile.parent_path());
        if (!IsInside(chartSet, root))
            return "The chart set folder would lie outside Songs.";
        placeChart(chartSet);
        plan.chartExists = fs::exists(chartSet);
        return plan;
    }
    void RequireParsed(const bool parsed, const char *message)
    {
        if (!parsed)
            Fail(message);
    }
    // The chart pair under its final names, with the YMP pointing at the renamed YME and the
    // background's file name inside the song's BG folder.
    void StageChart(const ConvertedOsuChart &chart, const OsuPlacement &plan, const fs::path &background,
                    const fs::path &stage)
    {
        const auto folder = stage / L"pattern";
        fs::create_directory(folder);
        auto text = WithHeaderValue(ReadText(chart.patternFile), "Effect file", Utf8(plan.effectFile.filename()));
        if (!background.empty())
            text = WithHeaderValue(text, "BG", Utf8(background));
        WriteText(folder / plan.patternFile.filename(), text);
        fs::copy_file(chart.effectFile, folder / plan.effectFile.filename(), fs::copy_options::none);
        const ChartParser parser;
        const auto pattern = parser.ParsePatternFile(folder / plan.patternFile.filename());
        RequireParsed(pattern.Succeeded() && parser.ParseEffectFile(folder / plan.effectFile.filename()).Succeeded(),
                      "The renamed chart pair failed parsing.");
        const bool sameReferences = pattern.document.effectFile == plan.effectFile.filename() &&
                                    pattern.document.backgroundFile == background;
        RequireParsed(sameReferences && pattern.document.notes.size() == chart.pattern.notes.size(),
                      "The renamed chart no longer matches the converted chart.");
    }
    void StageMusic(const ConvertedOsuChart &chart, const OsuPlacement &plan, const fs::path &stage)
    {
        const auto folder = stage / L"music";
        fs::create_directory(folder);
        // Resolve found the audio; if it is gone since, that is a real failure.
        auto audio = SourceAudio(chart);
        if (const auto *problem = std::get_if<std::string>(&audio))
            Fail(*problem);
        fs::copy_file(std::get<fs::path>(audio), folder / plan.audioName, fs::copy_options::none);
        WriteText(folder / plan.musicFile.filename(),
                  WithHeaderValue(ReadText(chart.musicFile), "File", Utf8(plan.audioName)));
        const auto music = ChartParser{}.ParseMusicFile(folder / plan.musicFile.filename());
        RequireParsed(music.Succeeded() && music.document.audioFile == plan.audioName,
                      "The renamed music metadata failed parsing.");
    }
    // Until Commit, the destructor takes back what a Publish already put into Songs: the music it moved,
    // then the chart and song folders it created (removed only while they are empty).
    class PublishRollback final
    {
      public:
        PublishRollback(const OsuPlacement &plan, const fs::path &musicFolder, const fs::path &chartFolder,
                        const bool songCreated) noexcept
            : plan_(plan), musicFolder_(musicFolder), chartFolder_(chartFolder), songCreated_(songCreated)
        {
        }
        ~PublishRollback()
        {
            if (committed_)
                return;
            std::error_code ignored;
            if (musicPublished)
            {
                fs::remove(plan_.musicFile, ignored);
                fs::remove(musicFolder_ / plan_.audioName, ignored);
                fs::remove(musicFolder_, ignored);
            }
            if (chartCreated)
                fs::remove(chartFolder_, ignored);
            if (songCreated_)
                fs::remove(plan_.songFolder, ignored);
        }
        PublishRollback(const PublishRollback &) = delete;
        PublishRollback &operator=(const PublishRollback &) = delete;
        void Commit() noexcept
        {
            committed_ = true;
        }
        bool musicPublished{}, chartCreated{};

      private:
        // The caller's, declared before this guard.
        const OsuPlacement &plan_;
        const fs::path &musicFolder_, &chartFolder_;
        bool songCreated_{}, committed_{};
    };
    // Music first, then the complete chart pair.
    void Publish(const OsuPlacement &plan, const fs::path &stage)
    {
        const auto musicFolder = plan.musicFile.parent_path(), patternFolder = plan.patternFile.parent_path();
        const auto chartFolder = patternFolder.parent_path();
        PublishRollback rollback(plan, musicFolder, chartFolder, fs::create_directories(plan.songFolder));
        if (plan.newSong)
        {
            fs::rename(stage / L"music", musicFolder);
            rollback.musicPublished = true;
        }
        rollback.chartCreated = fs::create_directory(chartFolder);
        fs::rename(stage / L"pattern", patternFolder);
        rollback.Commit();
    }
    [[noreturn]] void FailFileSystem(const fs::filesystem_error &error)
    {
        Fail("File system error " + std::to_string(error.code().value()) + ": " + Utf8(error.path1()));
    }
} // namespace

std::variant<OsuPlacement, std::string> PlanOsuPlacement(const fs::path &songsRoot, const ConvertedOsuChart &chart)
{
    // A real failure while looking (a folder that cannot be read) is reported in the plan's place too, so that
    // one difficulty's row says why instead of the whole scan failing.
    try
    {
        return Resolve(fs::weakly_canonical(fs::absolute(songsRoot)), chart);
    }
    catch (const fs::filesystem_error &error)
    {
        return "File system error " + std::to_string(error.code().value()) + ": " + Utf8(error.path1());
    }
    catch (const std::exception &error)
    {
        return std::string(error.what());
    }
}

std::variant<OsuPlacement, std::string> PlaceConvertedOsuChart(const fs::path &songsRoot,
                                                               const ConvertedOsuChart &chart)
{
    try
    {
        const auto root = fs::weakly_canonical(fs::absolute(songsRoot));
        // Declared before the staging owners so their rollback finishes before the root unlocks.
        auto lock = SongsImportLock::Take(root);
        if (auto *problem = std::get_if<std::string>(&lock))
            return std::move(*problem);
        auto resolved = Resolve(root, chart);
        if (auto *problem = std::get_if<std::string>(&resolved))
            return std::move(*problem);
        const auto plan = std::get<OsuPlacement>(std::move(resolved));
        if (plan.chartExists)
            return "This chart set folder already exists: " + Utf8(plan.patternFile.parent_path());
        const StagingFolder stage(root.parent_path());
        StagedBackground background;
        if (auto problem = background.Stage(chart, plan.songFolder, stage.path))
            return std::move(*problem);
        StageChart(chart, plan, background.Name(), stage.path);
        if (plan.newSong)
            StageMusic(chart, plan, stage.path);
        if (auto problem = background.Publish())
            return std::move(*problem);
        Publish(plan, stage.path);
        background.Commit();
        return plan;
    }
    catch (const fs::filesystem_error &error)
    {
        FailFileSystem(error);
    }
}

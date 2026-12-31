#include "OsuSongPlacement.h"
#include "App/FileAccess.h"
#include "Catalog/ChartHash.h"
#include "Catalog/SongLayout.h"
#include "Model/Submodules/NotationText.h"
#include "Parsing/ChartParser.h"
#include "Utf8/Utf8.h"
#include "Utility/SharedFile.h"
#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <exception>
#include <fstream>
#include <optional>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace
{
    namespace fs = std::filesystem;

    constexpr int FolderAttempts = 100;
    constexpr std::size_t CompareChunk = 65536;

    bool IsInside(const fs::path &child, const fs::path &parent)
    {
        const auto relative = child.lexically_relative(parent);
        if (relative.empty() || relative == "." || relative.is_absolute())
            return false;
        return std::ranges::none_of(relative, [](const auto &part) { return part == ".."; });
    }
    // Whether two files hold the same bytes, or why they could not be compared.
    std::variant<bool, std::string> SameContents(const fs::path &left, const fs::path &right)
    {
        std::error_code error;
        const auto leftSize = fs::file_size(left, error);
        if (error)
            return FileSystemProblem(error, left);
        const auto rightSize = fs::file_size(right, error);
        if (error)
            return FileSystemProblem(error, right);
        if (leftSize != rightSize)
            return false;
        std::ifstream a(left, std::ios::binary), b(right, std::ios::binary);
        if (!a || !b)
            return "Cannot compare file contents: " + utf8::GenericPathToUtf8Lossy(left);
        std::vector<char> x(CompareChunk), y(CompareChunk);
        do
        {
            a.read(x.data(), static_cast<std::streamsize>(x.size()));
            b.read(y.data(), static_cast<std::streamsize>(y.size()));
            if (a.bad() || b.bad())
                return "File content comparison failed: " + utf8::GenericPathToUtf8Lossy(left);
            if (a.gcount() != b.gcount() || !std::equal(x.begin(), x.begin() + a.gcount(), y.begin()))
                return false;
        } while (a.gcount() != 0);
        return true;
    }
    // Why the file could not be written, or nothing when it was.
    std::optional<std::string> WriteText(const fs::path &path, const std::string_view text)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.close();
        if (!file)
            return "Cannot write staged file: " + utf8::GenericPathToUtf8Lossy(path);
        return std::nullopt;
    }
    // The text of a converted file on its way into Songs.
    struct HeaderText
    {
        std::string text;
    };
    // The file's text, or why it cannot be read.
    std::variant<HeaderText, std::string> ReadConverted(const fs::path &path)
    {
        auto read = ReadWholeFile(path);
        if (!read)
            return "Cannot read converted file: " + utf8::GenericPathToUtf8Lossy(path);
        return HeaderText{std::move(*read)};
    }
    // The text with the value of its first "<key>: value" line replaced and every other byte kept, or why not: it
    // has no such line.
    std::variant<HeaderText, std::string> WithHeaderValue(const HeaderText &header, const std::string_view key,
                                                          const std::string_view value)
    {
        const auto &text = header.text;
        const std::string prefix = std::string(key) + ":";
        for (std::size_t line = 0; line < text.size();)
        {
            const auto newline = text.find('\n', line);
            const auto end = newline == std::string::npos ? text.size() : newline;
            if (text.compare(line, prefix.size(), prefix) == 0)
            {
                const auto contentEnd = end > line && text[end - 1] == '\r' ? end - 1 : end;
                return HeaderText{text.substr(0, line) + prefix + " " + std::string(value) + text.substr(contentEnd)};
            }
            line = end + 1;
        }
        return "Converted file has no " + std::string(key) + " line.";
    }

    // Exclusive for one Songs root across processes. CREATE_NEW never opens a user's own file,
    // and the OS deletes the marker when the handle closes, even if the process is killed.
    class SongsImportLock final
    {
      public:
        // The lock, or why it cannot be taken: another import holds it, or its path is occupied.
        [[nodiscard]] static std::variant<SongsImportLock, std::string> Take(const fs::path &songsRoot)
        {
            std::error_code error;
            fs::create_directories(songsRoot, error);
            if (error)
                return FileSystemProblem(error, songsRoot);
            const auto path = songsRoot / L".osu-import.lock";
            PhantomCore::UniqueHandle handle(
                ::CreateFileW(path.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr));
            if (!handle)
                return "Another import into this Songs folder is running, or its lock path is occupied (Windows error " +
                       std::to_string(::GetLastError()) + "): " + utf8::GenericPathToUtf8Lossy(path);
            return SongsImportLock(std::move(handle));
        }
        // Moving hands the handle over; only the last owner closes it.
        SongsImportLock(SongsImportLock &&) noexcept = default;
        SongsImportLock(const SongsImportLock &) = delete;
        SongsImportLock &operator=(const SongsImportLock &) = delete;
        SongsImportLock &operator=(SongsImportLock &&) = delete;

      private:
        explicit SongsImportLock(PhantomCore::UniqueHandle handle) noexcept : handle_(std::move(handle))
        {
        }
        PhantomCore::UniqueHandle handle_;
    };

    // A private folder beside Songs (same volume), so the live catalog never sees half-written files. Empty until
    // Create made it; removed with this object.
    class StagingFolder final
    {
      public:
        StagingFolder() = default;
        ~StagingFolder()
        {
            std::error_code ignored;
            if (!path_.empty())
                fs::remove_all(path_, ignored);
        }
        StagingFolder(const StagingFolder &) = delete;
        StagingFolder &operator=(const StagingFolder &) = delete;
        // Why the folder could not be made, or nothing when it was.
        [[nodiscard]] std::optional<std::string> Create(const fs::path &parent)
        {
            const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
            std::error_code error;
            for (int retry = 0; retry < FolderAttempts; ++retry)
            {
                auto candidate =
                    parent / (L".osu-import-" + std::to_wstring(nonce) + L"-" + std::to_wstring(retry) + L".tmp");
                if (fs::create_directory(candidate, error))
                {
                    path_ = std::move(candidate);
                    return std::nullopt;
                }
                if (error)
                    return FileSystemProblem(error, candidate);
            }
            return "Cannot create a private staging folder beside Songs.";
        }
        [[nodiscard]] const fs::path &Path() const noexcept
        {
            return path_;
        }

      private:
        fs::path path_;
    };

    // The image the chart's background names, inside its osu! song folder; empty when it names none. Why it cannot be
    // used: missing, or outside that folder.
    std::variant<fs::path, std::string> SourceBackground(const ConvertedOsuChart &chart)
    {
        const auto &relative = chart.pattern.backgroundFile;
        if (relative.empty())
            return fs::path{};
        std::error_code error;
        const auto sourceRoot = fs::canonical(chart.sourceFolder, error);
        if (error)
            return FileSystemProblem(error, chart.sourceFolder);
        auto source = fs::weakly_canonical(sourceRoot / relative, error);
        if (error)
            return FileSystemProblem(error, sourceRoot / relative);
        std::error_code unknown;
        if (!IsInside(source, sourceRoot) || !fs::is_regular_file(source, unknown))
            return "Background image is missing or lies outside the osu! song folder: " + utf8::GenericPathToUtf8Lossy(relative);
        return source;
    }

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
            auto found = SourceBackground(chart);
            if (auto *problem = std::get_if<std::string>(&found))
                return std::move(*problem);
            const auto &source = std::get<fs::path>(found);
            if (source.empty())
                return std::nullopt;
            std::error_code error;
            name_ = chart.pattern.backgroundFile.filename();
            destination_ = songFolder / SongLayout::BackgroundFolder / name_;
            staged_ = stage / L"background.tmp";
            fs::copy_file(source, staged_, fs::copy_options::none, error);
            if (error)
                return FileSystemProblem(error, source);
            auto existing = Existing();
            if (auto *problem = std::get_if<std::string>(&existing))
                return std::move(*problem);
            const auto match = std::get<Match>(existing);
            if (match == Match::Different)
                return DifferentImage();
            reused_ = match == Match::Same;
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
        // Why the image cannot go in: a different one took its name meanwhile, or the move failed.
        [[nodiscard]] std::optional<std::string> Publish()
        {
            if (name_.empty() || reused_)
                return std::nullopt;
            if (auto problem = CreateParents())
                return problem;
            // Same-volume move that never replaces a file another import created meanwhile.
            if (::MoveFileExW(staged_.c_str(), destination_.c_str(), 0))
            {
                published_ = true;
                return std::nullopt;
            }
            const auto code = ::GetLastError();
            const bool occupied = code == ERROR_ALREADY_EXISTS || code == ERROR_FILE_EXISTS;
            auto existing = occupied ? Existing() : std::variant<Match, std::string>{Match::Absent};
            if (auto *problem = std::get_if<std::string>(&existing))
                return std::move(*problem);
            const auto match = std::get<Match>(existing);
            if (match == Match::Different)
                return DifferentImage();
            if (match == Match::Absent)
                return "Cannot publish the background image (Windows error " + std::to_string(code) + ").";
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
        // What has the destination's name, or why it could not be looked at.
        [[nodiscard]] std::variant<Match, std::string> Existing() const
        {
            std::error_code error;
            const bool exists = fs::exists(destination_, error);
            if (error)
                return FileSystemProblem(error, destination_);
            if (!exists)
                return Match::Absent;
            const bool regular = fs::is_regular_file(destination_, error);
            if (error)
                return FileSystemProblem(error, destination_);
            if (!regular)
                return Match::Different;
            auto same = SameContents(staged_, destination_);
            if (auto *problem = std::get_if<std::string>(&same))
                return std::move(*problem);
            return std::get<bool>(same) ? Match::Same : Match::Different;
        }
        [[nodiscard]] std::string DifferentImage() const
        {
            return "A different background image already has this name: " + utf8::GenericPathToUtf8Lossy(destination_);
        }
        // Why the BG folder (and the song folder above it) could not be made, or nothing.
        [[nodiscard]] std::optional<std::string> CreateParents()
        {
            std::vector<fs::path> missing;
            std::error_code error;
            for (auto parent = destination_.parent_path(); !fs::exists(parent, error); parent = parent.parent_path())
            {
                if (error)
                    return FileSystemProblem(error, parent);
                missing.push_back(parent);
            }
            for (auto folder = missing.rbegin(); folder != missing.rend(); ++folder)
            {
                if (fs::create_directory(*folder, error))
                    created_.push_back(*folder);
                if (error)
                    return FileSystemProblem(error, *folder);
            }
            return std::nullopt;
        }
        fs::path name_, destination_, staged_;
        std::vector<fs::path> created_;
        bool published_{}, reused_{}, committed_{};
    };

    // The chart's audio, or why it cannot be used: it is missing or outside the osu! song folder.
    std::variant<fs::path, std::string> SourceAudio(const ConvertedOsuChart &chart)
    {
        std::error_code error;
        const auto sourceRoot = fs::canonical(chart.sourceFolder, error);
        if (error)
            return FileSystemProblem(error, chart.sourceFolder);
        auto audio = fs::weakly_canonical(sourceRoot / chart.music.audioFile, error);
        if (error)
            return FileSystemProblem(error, sourceRoot / chart.music.audioFile);
        std::error_code unknown;
        if (!IsInside(audio, sourceRoot) || !fs::is_regular_file(audio, unknown))
            return "Audio file is missing or lies outside the osu! song folder: " + utf8::GenericPathToUtf8Lossy(chart.music.audioFile);
        return audio;
    }
    // Whether the YMM names audio inside Songs with the same bytes as `audio`, or why it could not be compared.
    std::variant<bool, std::string> HoldsSameAudio(const fs::path &ymm, const fs::path &root, const fs::path &audio)
    {
        const auto music = ChartParser{}.ParseMusicFile(ymm);
        if (!music.Succeeded())
            return false;
        std::error_code error;
        const auto named = ymm.parent_path() / music.document.audioFile;
        const auto existing = fs::weakly_canonical(named, error);
        if (error)
            return FileSystemProblem(error, named);
        std::error_code unknown;
        if (!IsInside(existing, root) || !fs::is_regular_file(existing, unknown))
            return false;
        return SameContents(audio, existing);
    }
    // Why a new song cannot join the folder named after its audio's SHA-256.
    std::string OtherAudioProblem(const fs::path &songFolder)
    {
        return "The song folder named after this audio's SHA-256 holds other audio or invalid metadata: " +
               utf8::GenericPathToUtf8Lossy(songFolder);
    }
    // The YMM of a song folder that already holds byte-identical audio; none for a new song. The folder a new song
    // would take is looked at first; any other song folder (older names, another Title, folders made by hand) with
    // the same audio is joined too. Why not, when the folder to take holds something else.
    std::variant<std::optional<fs::path>, std::string> FindSharedMusic(const fs::path &root, const fs::path &audio,
                                                                       const fs::path &newFolder)
    {
        // A song folder without a Music folder (for example only a BG) still accepts new music. Other audio
        // under this name only gets there by hand; it is reported, never replaced.
        std::error_code error;
        const auto newMusic = newFolder / SongLayout::MusicFolder;
        const bool taken = fs::exists(newMusic, error);
        if (error)
            return FileSystemProblem(error, newMusic);
        if (taken)
        {
            const auto existing = SongLayout::FindMusicMetadata(newFolder);
            const auto *const path = std::get_if<fs::path>(&existing);
            if (path == nullptr)
                return OtherAudioProblem(newFolder);
            auto same = HoldsSameAudio(*path, root, audio);
            if (auto *problem = std::get_if<std::string>(&same))
                return std::move(*problem);
            if (!std::get<bool>(same))
                return OtherAudioProblem(newFolder);
            return *path;
        }
        // A folder that cannot be read is passed over: the chart then makes a song folder of its own.
        std::vector<fs::path> candidates;
        for (fs::directory_iterator entry(root, error), end; !error && entry != end; entry.increment(error))
        {
            std::error_code unknown;
            if (!entry->is_directory(unknown))
                continue;
            const auto music = SongLayout::FindMusicMetadata(entry->path());
            if (const auto *const path = std::get_if<fs::path>(&music))
                candidates.push_back(*path);
        }
        std::ranges::sort(candidates);
        for (const auto &candidate : candidates)
        {
            auto same = HoldsSameAudio(candidate, root, audio);
            if (auto *problem = std::get_if<std::string>(&same))
                return std::move(*problem);
            if (std::get<bool>(same))
                return candidate;
        }
        return std::nullopt;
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
               std::to_string(limit) + (folder ? " for a folder: " : " for a file: ") + utf8::GenericPathToUtf8Lossy(path);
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
            utf8::PathFromUtf8Lossy(
                SongLayout::FileNamePart(NotationText(music.names, music.romanizedName, TextNotation::Romanized)))
                .native();
        const std::string_view maker =
            chart.pattern.makers.empty() ? std::string_view{} : std::string_view{chart.pattern.makers.front().name};
        // A new song folder is named by the start of its Title, for people, and its audio: the SHA-256 of the bytes,
        // all 64 digits, never shortened (user decisions 2026-11-23, 2026-12-03). Other audio with the same title
        // gets a folder of its own; nothing reads the name back.
        auto audioHash = AudioFileHash(audio);
        if (auto *failure = std::get_if<HashFailure>(&audioHash))
            return std::move(failure->message);
        const auto newFolder =
            root / (Leading(title, FolderTitleCharacters) + utf8::PathFromUtf8Lossy(std::get<std::string>(audioHash)).native());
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
        const auto stem = ChartStem(title, utf8::PathFromUtf8Lossy(SongLayout::NamePart(chart.pattern.name)).native(),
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
                   utf8::GenericPathToUtf8Lossy(chartSetPath);
        std::error_code error;
        const auto chartSet = fs::weakly_canonical(plan.patternFile.parent_path(), error);
        if (error)
            return FileSystemProblem(error, plan.patternFile.parent_path());
        if (!IsInside(chartSet, root))
            return "The chart set folder would lie outside Songs.";
        placeChart(chartSet);
        plan.chartExists = fs::exists(chartSet, error);
        if (error)
            return FileSystemProblem(error, chartSet);
        // A chart already in Songs has its image there and needs none.
        if (plan.chartExists)
            return plan;
        auto background = SourceBackground(chart);
        if (auto *problem = std::get_if<std::string>(&background))
            return std::move(*problem);
        return plan;
    }
    // The chart pair under its final names, with the YMP pointing at the renamed YME and the
    // background's file name inside the song's BG folder. Why it could not be staged, or nothing.
    std::optional<std::string> StageChart(const ConvertedOsuChart &chart, const OsuPlacement &plan,
                                          const fs::path &background, const fs::path &stage)
    {
        const auto folder = stage / L"pattern";
        std::error_code error;
        fs::create_directory(folder, error);
        if (error)
            return FileSystemProblem(error, folder);
        auto text = ReadConverted(chart.patternFile);
        if (const auto *read = std::get_if<HeaderText>(&text))
            text = WithHeaderValue(*read, "Effect file", utf8::GenericPathToUtf8Lossy(plan.effectFile.filename()));
        const auto *renamed = std::get_if<HeaderText>(&text);
        if (renamed != nullptr && !background.empty())
            text = WithHeaderValue(*renamed, "BG", utf8::GenericPathToUtf8Lossy(background));
        if (auto *problem = std::get_if<std::string>(&text))
            return std::move(*problem);
        const auto staged = folder / plan.patternFile.filename();
        if (auto problem = WriteText(staged, std::get<HeaderText>(text).text))
            return problem;
        fs::copy_file(chart.effectFile, folder / plan.effectFile.filename(), fs::copy_options::none, error);
        if (error)
            return FileSystemProblem(error, chart.effectFile);
        const ChartParser parser;
        const auto pattern = parser.ParsePatternFile(staged);
        if (!pattern.Succeeded() || !parser.ParseEffectFile(folder / plan.effectFile.filename()).Succeeded())
            return "The renamed chart pair failed parsing.";
        const bool sameReferences = pattern.document.effectFile == plan.effectFile.filename() &&
                                    pattern.document.backgroundFile == background;
        if (!sameReferences || pattern.document.notes.size() != chart.pattern.notes.size())
            return "The renamed chart no longer matches the converted chart.";
        return std::nullopt;
    }
    // The music metadata and audio under their final names. Why they could not be staged, or nothing.
    std::optional<std::string> StageMusic(const ConvertedOsuChart &chart, const OsuPlacement &plan,
                                          const fs::path &stage)
    {
        const auto folder = stage / L"music";
        std::error_code error;
        fs::create_directory(folder, error);
        if (error)
            return FileSystemProblem(error, folder);
        // Resolve found the audio; if it is gone since, the placement fails.
        auto audio = SourceAudio(chart);
        if (auto *problem = std::get_if<std::string>(&audio))
            return std::move(*problem);
        const auto &source = std::get<fs::path>(audio);
        fs::copy_file(source, folder / plan.audioName, fs::copy_options::none, error);
        if (error)
            return FileSystemProblem(error, source);
        auto renamed = ReadConverted(chart.musicFile);
        if (const auto *read = std::get_if<HeaderText>(&renamed))
            renamed = WithHeaderValue(*read, "File", utf8::GenericPathToUtf8Lossy(plan.audioName));
        if (auto *problem = std::get_if<std::string>(&renamed))
            return std::move(*problem);
        if (auto problem = WriteText(folder / plan.musicFile.filename(), std::get<HeaderText>(renamed).text))
            return problem;
        const auto music = ChartParser{}.ParseMusicFile(folder / plan.musicFile.filename());
        if (!music.Succeeded() || music.document.audioFile != plan.audioName)
            return "The renamed music metadata failed parsing.";
        return std::nullopt;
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
        const OsuPlacement &plan_; // style-allow(reference-member): one call
        const fs::path &musicFolder_, &chartFolder_; // style-allow(reference-member): one call
        bool songCreated_{}, committed_{};
    };
    // Music first, then the complete chart pair. Why it could not be published, or nothing; a failure takes back
    // what this call put into Songs.
    std::optional<std::string> Publish(const OsuPlacement &plan, const fs::path &stage)
    {
        const auto musicFolder = plan.musicFile.parent_path(), patternFolder = plan.patternFile.parent_path();
        const auto chartFolder = patternFolder.parent_path();
        std::error_code error;
        const bool songCreated = fs::create_directories(plan.songFolder, error);
        if (error)
            return FileSystemProblem(error, plan.songFolder);
        PublishRollback rollback(plan, musicFolder, chartFolder, songCreated);
        if (plan.newSong)
        {
            fs::rename(stage / L"music", musicFolder, error);
            if (error)
                return FileSystemProblem(error, stage / L"music");
            rollback.musicPublished = true;
        }
        rollback.chartCreated = fs::create_directory(chartFolder, error);
        if (error)
            return FileSystemProblem(error, chartFolder);
        fs::rename(stage / L"pattern", patternFolder, error);
        if (error)
            return FileSystemProblem(error, stage / L"pattern");
        rollback.Commit();
        return std::nullopt;
    }
    // Songs as a canonical absolute path, or why it cannot be resolved.
    std::variant<fs::path, std::string> CanonicalRoot(const fs::path &songsRoot)
    {
        std::error_code error;
        const auto absolute = fs::absolute(songsRoot, error);
        if (error)
            return FileSystemProblem(error, songsRoot);
        auto root = fs::weakly_canonical(absolute, error);
        if (error)
            return FileSystemProblem(error, absolute);
        return root;
    }
} // namespace

std::variant<OsuPlacement, std::string> PlanOsuPlacement(const fs::path &songsRoot, const ConvertedOsuChart &chart)
{
    // A real failure while looking (a folder that cannot be read) is reported in the plan's place too, so that
    // one difficulty's row says why instead of the whole scan failing.
    auto root = CanonicalRoot(songsRoot);
    if (auto *problem = std::get_if<std::string>(&root))
        return std::move(*problem);
    return Resolve(std::get<fs::path>(root), chart);
}

std::variant<OsuPlacement, std::string> PlaceConvertedOsuChart(const fs::path &songsRoot,
                                                               const ConvertedOsuChart &chart)
{
    auto canonical = CanonicalRoot(songsRoot);
    if (auto *problem = std::get_if<std::string>(&canonical))
        return std::move(*problem);
    const auto &root = std::get<fs::path>(canonical);
    // Declared before the staging owners so their rollback finishes before the root unlocks.
    auto lock = SongsImportLock::Take(root);
    if (auto *problem = std::get_if<std::string>(&lock))
        return std::move(*problem);
    auto resolved = Resolve(root, chart);
    if (auto *problem = std::get_if<std::string>(&resolved))
        return std::move(*problem);
    const auto plan = std::get<OsuPlacement>(std::move(resolved));
    if (plan.chartExists)
        return "This chart set folder already exists: " + utf8::GenericPathToUtf8Lossy(plan.patternFile.parent_path());
    StagingFolder stage;
    if (auto problem = stage.Create(root.parent_path()))
        return std::move(*problem);
    StagedBackground background;
    if (auto problem = background.Stage(chart, plan.songFolder, stage.Path()))
        return std::move(*problem);
    if (auto problem = StageChart(chart, plan, background.Name(), stage.Path()))
        return std::move(*problem);
    if (plan.newSong)
        if (auto problem = StageMusic(chart, plan, stage.Path()))
            return std::move(*problem);
    if (auto problem = background.Publish())
        return std::move(*problem);
    if (auto problem = Publish(plan, stage.Path()))
        return std::move(*problem);
    background.Commit();
    return plan;
}

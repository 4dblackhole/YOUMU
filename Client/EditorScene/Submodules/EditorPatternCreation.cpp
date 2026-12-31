#include "EditorPatternCreation.h"
#include "Catalog/SongLayout.h"
#include "Editing/ChartEditor.h"
#include "Parsing/ChartParser.h"
#include "Utf8/Utf8.h"
#include <Windows.h>
#include <algorithm>
#include <limits>
#include <optional>
#include <system_error>

namespace fs = std::filesystem;

namespace
{
    bool Within(const fs::path &path, const fs::path &root)
    {
        const auto relative = path.lexically_relative(root);
        return !relative.empty() && !relative.has_root_path() &&
               std::ranges::none_of(relative, [](const auto &part) { return part == L".."; });
    }
    bool IsFilenameComponent(std::string_view name)
    {
        if (name.empty() || name.find_first_of("<>:\"/\\|?*\r\n\t") != name.npos)
            return false;
        if (name.front() == ' ' || name.back() == ' ' || name.back() == '.')
            return false;
        return std::ranges::none_of(name, [](unsigned char c) { return c < 32; });
    }
    std::variant<fs::path, CreationFailure> DifficultyName(std::string_view name)
    {
        if (!IsFilenameComponent(name))
            return CreationFailure{Failure::InvalidName, "Difficulty name must be one valid filename component."};
        auto path = utf8::PathFromUtf8Lossy(name);
        const bool dotPath = path == L"." || path == L"..";
        if (path.has_root_path() || path != path.filename() || dotPath)
            return CreationFailure{Failure::InvalidName, "Difficulty name must not be a path."};
        return path;
    }
    // Chart/<first maker - difficulty name>/ of the song folder that holds the YMM.
    std::variant<fs::path, CreationFailure> ChartSetFolder(const fs::path &music, const PatternDocument &metadata)
    {
        const auto song = SongLayout::SongFolderOfMusic(music);
        if (!song)
            return CreationFailure{Failure::InvalidMetadata,
                                   "The selected song's YMM is not in a song folder's Music folder."};
        const std::string_view maker = metadata.makers.empty() ? std::string_view{} : metadata.makers.front().name;
        return *song / SongLayout::ChartFolder / SongLayout::FolderName(maker, metadata.name);
    }
    std::string SystemMessage(const DWORD error)
    {
        return std::system_category().message(static_cast<int>(error));
    }
    CreationFailure WriteFailure(std::string detail)
    {
        return {Failure::WriteFailed, std::move(detail)};
    }
    // Writes and flushes every byte. Returns the error to report when a byte did not reach the disk.
    std::optional<DWORD> WriteAndFlush(const PhantomCore::UniqueHandle &file, const std::string &bytes)
    {
        DWORD count{};
        const bool writeSucceeded =
            WriteFile(file.Get(), bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr);
        const bool written = writeSucceeded && count == bytes.size();
        const DWORD error = writeSucceeded ? ERROR_WRITE_FAULT : GetLastError();
        const bool flushed = written && FlushFileBuffers(file.Get());
        const DWORD flushError = flushed ? ERROR_SUCCESS : GetLastError();
        if (written && flushed)
            return std::nullopt;
        return written ? flushError : error;
    }
    // Creates the file and fills it, or returns why not. A file this call created and could not fill is removed;
    // a file that was already there is left alone.
    std::optional<CreationFailure> WriteNewFile(const fs::path &path, const std::string &bytes)
    {
        if (bytes.size() > (std::numeric_limits<DWORD>::max)())
            return WriteFailure("The new chart exceeds the file writer's size range.");
        std::optional<DWORD> failed;
        {
            const PhantomCore::UniqueHandle file{
                CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)};
            if (!file)
                return WriteFailure(SystemMessage(GetLastError()));
            failed = WriteAndFlush(file, bytes);
        } // Closed here, so the file can be removed.
        if (!failed)
            return std::nullopt;
        std::error_code ignored;
        fs::remove(path, ignored); // Only the file created by this call.
        return WriteFailure(SystemMessage(*failed));
    }
    // Removes what Create made when a later step fails: the YMP, then the folder, which is removed
    // non-recursively so unrelated files are never removed. Commit keeps both.
    class CreationRollback final
    {
      public:
        CreationRollback(const fs::path &folder, const fs::path &pattern) noexcept : folder_(folder), pattern_(pattern) {}
        CreationRollback(const CreationRollback &) = delete;
        CreationRollback &operator=(const CreationRollback &) = delete;
        ~CreationRollback()
        {
            if (committed_ || !folderCreated_)
                return;
            std::error_code ignored;
            if (patternWritten_)
                fs::remove(pattern_, ignored);
            fs::remove(folder_, ignored);
        }
        void FolderCreated() noexcept { folderCreated_ = true; }
        void PatternWritten() noexcept { patternWritten_ = true; }
        void Commit() noexcept { committed_ = true; }

      private:
        // Locals of Create, declared before this guard.
        const fs::path &folder_; // style-allow(reference-member): one call
        const fs::path &pattern_; // style-allow(reference-member): one call
        bool folderCreated_{}, patternWritten_{}, committed_{};
    };
} // namespace
std::variant<SongCatalogPattern, CreationFailure> TryCreate(const fs::path &songsRoot, const SongCatalogEntry &song,
                                                            const PatternDocument &metadata)
{
    const auto root = fs::absolute(songsRoot).lexically_normal();
    const auto music = fs::absolute(song.metadataPath).lexically_normal();
    auto difficulty = DifficultyName(metadata.name);
    if (auto *failure = std::get_if<CreationFailure>(&difficulty))
        return std::move(*failure);
    const auto name = std::get<fs::path>(std::move(difficulty));
    if (!Within(music, root) || !ChartParser{}.ParseMusicFile(music).Succeeded())
        return CreationFailure{Failure::InvalidMetadata, "The selected song's YMM is unavailable."};
    auto chartSet = ChartSetFolder(music, metadata);
    if (auto *failure = std::get_if<CreationFailure>(&chartSet))
        return std::move(*failure);
    const auto folder = std::get<fs::path>(std::move(chartSet));
    const auto filename = music.stem().wstring() + L" [" + name.wstring() + L"]";
    PatternDocument pattern;
    pattern.sourcePath = folder / (filename + L".ymp");
    pattern.effectFile = filename + L".yme";
    pattern.name = metadata.name;
    pattern.romanizedName = metadata.romanizedName;
    pattern.makers = metadata.makers;
    pattern.tags = metadata.tags;
    pattern.mode = "Taiko";
    pattern.baseBpm = metadata.baseBpm;
    pattern.patternOffsetMilliseconds = metadata.patternOffsetMilliseconds;
    pattern.judgementLevel = metadata.judgementLevel;
    pattern.backgroundFile = metadata.backgroundFile;
    pattern.backgroundOffsetX = metadata.backgroundOffsetX;
    pattern.backgroundOffsetY = metadata.backgroundOffsetY;
    EffectDocument effects;
    effects.sourcePath = folder / pattern.effectFile;
    const auto patternText = ChartEditor::WritePattern(pattern);
    const auto effectText = ChartEditor::WriteEffects(effects);
    const auto parsed = ChartParser{}.ParsePattern(patternText, pattern.sourcePath);
    if (!parsed.Succeeded() || ChartEditor::WritePattern(parsed.document) != patternText)
        return CreationFailure{Failure::InvalidMetadata, "Metadata must round-trip through the YMP format."};
    // Validate the same timing/automation invariants used when opening the editor. The draft met them on
    // every edit, so this stops nothing in practice; its alert matches the one an exception here opened.
    if (auto opened = ChartEditor::TryCreate(pattern, effects); auto *error = std::get_if<EditError>(&opened))
        return CreationFailure{Failure::InvalidMetadata, std::move(error->message)};
    SongCatalogPattern result{pattern.sourcePath, effects.sourcePath, pattern};
    CreationRollback rollback{folder, pattern.sourcePath};
    std::error_code error;
    fs::create_directories(folder.parent_path(), error);
    if (error)
        return WriteFailure(error.message());
    if (!fs::create_directory(folder, error))
    {
        if (error)
            return WriteFailure(error.message());
        return CreationFailure{Failure::ExistingFolder, "The chart set folder already exists."};
    }
    rollback.FolderCreated();
    if (auto failed = WriteNewFile(pattern.sourcePath, patternText))
        return std::move(*failed);
    rollback.PatternWritten();
    if (auto failed = WriteNewFile(effects.sourcePath, effectText))
        return std::move(*failed);
    rollback.Commit();
    return result;
}

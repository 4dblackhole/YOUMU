#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// One Songs folder of the player's: the name song select lists it by and where it is.
struct SongFolder
{
    std::wstring name;
    // Empty is the game's own Songs folder; a relative path starts at the executable's folder.
    std::filesystem::path path;
    friend bool operator==(const SongFolder &, const SongFolder &) = default;
};

// Where a SongFolder's path leads.
struct SongFolderPlaces
{
    std::filesystem::path ownSongs, executable;
    [[nodiscard]] std::filesystem::path Resolve(const std::filesystem::path &path) const;
};

// Why a folder is not taken.
enum class SongFolderProblem : std::uint8_t
{
    NameEmpty,
    NameInvalid, // Not one line of valid Unicode, or longer than SongFolders::MaximumNameLength.
    NameTaken,   // Another folder has it, in any case: folders are chosen by name.
    PathInvalid, // Neither absolute nor relative to the executable, or not one line of valid Unicode.
    PathTaken,   // Another folder is there, or one holds the other: its songs would be listed twice.
    TooMany,
};
// The reason in English, for Option.ini's warning and the options panel's notice.
[[nodiscard]] std::string_view SongFolderProblemText(SongFolderProblem problem) noexcept;

// The player's Songs folders in their order, the one new songs are put in, and the ones the two song selects show. There
// is always at least one, and every change keeps the names and places apart.
class SongFolders final
{
  public:
    static constexpr std::size_t MaximumFolders = 32, MaximumNameLength = 64;
    // Which song select a choice is for; each keeps its own.
    enum class Screen : std::uint8_t
    {
        Gameplay,
        Editor,
    };

    // The game's own Songs folder alone.
    SongFolders();
    // One folder at `path`, as Option.ini named it before there were several.
    [[nodiscard]] static SongFolders Of(std::filesystem::path path);
    // The name a folder starts with: its own, or its drive's; "Songs" for the game's own.
    [[nodiscard]] static std::wstring NameFor(const std::filesystem::path &path);

    [[nodiscard]] const std::vector<SongFolder> &All() const noexcept { return folders_; }
    [[nodiscard]] std::size_t ImportIndex() const noexcept { return import_; }
    [[nodiscard]] const SongFolder &ImportFolder() const noexcept { return folders_[import_]; }
    // The folder a song select shows; none shows every folder's songs.
    [[nodiscard]] std::optional<std::size_t> Shown(Screen screen) const noexcept;

    // Adds `folder` at the end, or puts it in the place of the folder at `index`, whose choices follow it. Why it is not
    // taken; the folders then stay as they were.
    [[nodiscard]] std::optional<SongFolderProblem> Add(SongFolder folder, const SongFolderPlaces &places);
    [[nodiscard]] std::optional<SongFolderProblem> Replace(std::size_t index, SongFolder folder,
                                                           const SongFolderPlaces &places);
    // Puts new songs at `path`: their folder moves there in its place of the list, with a name of its own choosing kept,
    // or, when another folder is there already, new songs go to that one. No other folder changes.
    [[nodiscard]] std::optional<SongFolderProblem> PlaceImport(std::filesystem::path path, const SongFolderPlaces &places);
    // Forgets the folder; its files stay. The game's own Songs folder follows the last one.
    void Remove(std::size_t index);
    // Moves the folder up (-1) or down (1); nothing at either end.
    void Move(std::size_t index, int step);
    void SetImport(std::size_t index);
    void Show(Screen screen, std::optional<std::size_t> index);
    // The place of the folder of this name, in any case.
    [[nodiscard]] std::optional<std::size_t> Find(std::wstring_view name) const;

    friend bool operator==(const SongFolders &, const SongFolders &) = default;

  private:
    [[nodiscard]] std::optional<SongFolderProblem> Check(const SongFolder &folder, std::optional<std::size_t> replaced,
                                                         const SongFolderPlaces &places) const;
    std::vector<SongFolder> folders_;
    std::size_t import_{};
    std::optional<std::size_t> gameplay_, editor_;
};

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
    // Its songs are osu!'s: the game puts no new song there, and the editor does not offer it (SongFolders::SetOsu).
    bool osu{};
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
    // The folder a song select shows; none shows every folder's songs. The editor never shows an osu! folder.
    [[nodiscard]] std::optional<std::size_t> Shown(Screen screen) const noexcept;

    // Adds `folder` at the end, or puts it in the place of the folder at `index`, whose choices follow it. Why it is not
    // taken; the folders then stay as they were.
    [[nodiscard]] std::optional<SongFolderProblem> Add(SongFolder folder, const SongFolderPlaces &places);
    [[nodiscard]] std::optional<SongFolderProblem> Replace(std::size_t index, SongFolder folder,
                                                           const SongFolderPlaces &places);
    // Puts new songs at `path`: their folder moves there in its place of the list, with a name of its own choosing kept,
    // or, when another folder is there already, new songs go to that one. No other folder changes.
    [[nodiscard]] std::optional<SongFolderProblem> PlaceImport(std::filesystem::path path, const SongFolderPlaces &places);
    // Forgets the folder; its files stay. New songs then go to the first folder that takes them. The game's own Songs
    // folder follows the last one that did.
    void Remove(std::size_t index);
    // Moves the folder up (-1) or down (1); nothing at either end.
    void Move(std::size_t index, int step);
    // Whether new songs can go to the folder at `index`.
    [[nodiscard]] bool TakesNewSongs(const std::size_t index) const noexcept
    {
        return index < folders_.size() && !folders_[index].osu;
    }
    // Nothing for a folder that takes no new songs.
    void SetImport(std::size_t index);
    // Marks a folder as osu!'s, or as one of the game's again. New songs then go to the first folder that takes them;
    // the game's own Songs folder is added when none would, so a mark that leaves no room for it is not taken. The own
    // folder and one that overlaps it are never osu!'s. A folder that moves to another place (Replace) loses the mark.
    void SetOsu(std::size_t index, bool osu, const SongFolderPlaces &places);
    void Show(Screen screen, std::optional<std::size_t> index);
    // Whether a song select offers the folder at `index`: the editor has no use for osu!'s.
    [[nodiscard]] bool IsShownIn(const Screen screen, const std::size_t index) const noexcept
    {
        return screen == Screen::Gameplay || !folders_[index].osu;
    }
    // The place of the folder of this name, in any case.
    [[nodiscard]] std::optional<std::size_t> Find(std::wstring_view name) const;

    friend bool operator==(const SongFolders &, const SongFolders &) = default;

  private:
    [[nodiscard]] std::optional<SongFolderProblem> Check(const SongFolder &folder, std::optional<std::size_t> replaced,
                                                         const SongFolderPlaces &places) const;
    // Sends new songs to the first folder that takes them, the game's own added at the end when none does.
    void MoveImport();
    std::vector<SongFolder> folders_;
    std::size_t import_{};
    std::optional<std::size_t> gameplay_, editor_;
};

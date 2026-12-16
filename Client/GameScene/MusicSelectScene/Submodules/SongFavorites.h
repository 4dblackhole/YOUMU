#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// What a collection file says about a chart besides its hash, so a player who receives the file can
// tell which charts they are missing. Every field may be empty.
struct SongCollectionChart
{
    std::wstring title;
    std::wstring artist;
    std::wstring pattern;
    bool operator==(const SongCollectionChart &) const = default;
};

// One collection (shown as a favorites tab). The id only lives while the game runs; files keep the name.
struct SongFavoriteFolder
{
    std::uint64_t id{};
    std::wstring name;
    // Chart hash (Catalog/ChartHash.h, lowercase) to its label.
    std::map<std::string, SongCollectionChart> charts;
};

struct SongFavoritesValues
{
    std::uint64_t nextId{1};
    std::vector<SongFavoriteFolder> folders;
    [[nodiscard]] const SongFavoriteFolder *Find(std::uint64_t id) const noexcept;
    [[nodiscard]] SongFavoriteFolder *Find(std::uint64_t id) noexcept;
    // Letter case does not tell two names apart: each name is also a file name.
    [[nodiscard]] const SongFavoriteFolder *FindName(std::wstring_view name) const noexcept;
    // The new collection's id, or why the name cannot be used (UTF-8, shown to the player).
    [[nodiscard]] std::variant<std::uint64_t, std::string> Create(std::wstring name);
    // Why the collection cannot take the name; nothing when it was renamed.
    [[nodiscard]] std::optional<std::string> Rename(std::uint64_t id, std::wstring name);
    void Remove(std::uint64_t id);
    // Why the chart cannot join or leave the collection (no such collection, not a chart hash).
    [[nodiscard]] std::optional<std::string> SetMembership(std::uint64_t id, const std::string &chartHash, bool member,
                                                           SongCollectionChart label = {});
    // A collection read from a file joins the one with the same name (its charts are added, labels kept
    // where this side had none); otherwise it becomes a new collection. Returns the id it ends up in, or why it
    // could not join (a name CheckFolderName refuses, no id left).
    [[nodiscard]] std::variant<std::uint64_t, std::string> Merge(SongFavoriteFolder collection);
    // Why the name is taken by a collection (other than `except`, when one is renamed); nothing when it is free.
    [[nodiscard]] std::optional<std::string> NameProblem(std::wstring_view name,
                                                         std::optional<std::uint64_t> except = std::nullopt) const;
    // The name without the spaces around it, or why it cannot name a collection.
    [[nodiscard]] static std::variant<std::wstring, std::string> CheckFolderName(std::wstring_view name);
    [[nodiscard]] static bool SameName(std::wstring_view first, std::wstring_view second) noexcept;
};

// Collections are one JSON file each in a folder (Asset/Collections) so players can copy, send and
// import them. Without a folder everything stays in memory. The favorites.json of earlier versions
// (paths, all folders in one file) is moved in once by Load and then kept as favorites.v1.json.
class SongFavorites final
{
  public:
    // legacyFile: where the favorites.json of earlier versions may be; none when there is nothing to move in.
    explicit SongFavorites(std::optional<std::filesystem::path> directory = std::nullopt,
                           std::optional<std::filesystem::path> legacyFile = std::nullopt)
        : directory_(std::move(directory)), legacyFile_(std::move(legacyFile))
    {
    }
    [[nodiscard]] const SongFavoritesValues &Values() const noexcept { return values_; }
    [[nodiscard]] std::uint64_t Revision() const noexcept { return revision_; }
    // What the last Load could not read, or nothing.
    [[nodiscard]] const std::optional<std::string> &LoadWarning() const noexcept { return blocked_ ? blocked_ : loadWarning_; }
    // Reads every collection file. Unreadable files are skipped, reported and never overwritten.
    // Why something was skipped or the folder could not be read, or nothing when all was read.
    [[nodiscard]] std::optional<std::string> Load();
    // Writes the collections that changed, then removes the files of deleted or renamed ones.
    // Why they could not be written, or nothing when they were.
    [[nodiscard]] std::optional<std::string> Save(SongFavoritesValues candidate);

    // The collection, or why the file cannot be read (UTF-8, shown to the player).
    [[nodiscard]] static std::variant<SongFavoriteFolder, std::string> ReadCollectionFile(const std::filesystem::path &path);
    // Why the file could not be written, or nothing when it was.
    [[nodiscard]] static std::optional<std::string> WriteCollectionFile(const std::filesystem::path &path,
                                                                        const SongFavoriteFolder &collection);
    // The file name for a collection: characters Windows does not allow become '_'.
    [[nodiscard]] static std::wstring CollectionFileStem(std::wstring_view name);

  private:
    struct Scan;
    // The folder's collections, or why the folder cannot be read.
    [[nodiscard]] std::variant<Scan, std::string> ScanDirectory(const std::filesystem::path &directory) const;
    // Why the changes could not all be written, or nothing. Values and files are updated once every collection is
    // written, even when an old file could not be removed afterwards.
    [[nodiscard]] std::optional<std::string> WriteChanges(const std::filesystem::path &directory,
                                                          SongFavoritesValues &candidate);
    // Why favorites.json was not moved in, or nothing when it was.
    [[nodiscard]] std::optional<std::string> MoveLegacyFile(const std::filesystem::path &legacyFile);
    std::optional<std::filesystem::path> directory_; // None keeps the collections in memory.
    std::optional<std::filesystem::path> legacyFile_;
    SongFavoritesValues values_;
    // Each collection's files; more than one when several files had the same name.
    std::map<std::uint64_t, std::vector<std::filesystem::path>> files_;
    std::set<std::filesystem::path> unreadable_;
    std::optional<std::string> loadWarning_; // What Load skipped.
    // Why the folder could not be read; nothing in it is overwritten while this is set.
    std::optional<std::string> blocked_;
    std::uint64_t revision_{};
};

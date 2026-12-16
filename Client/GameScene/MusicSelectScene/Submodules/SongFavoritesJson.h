#pragma once
#include "SongFavorites.h"
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Private file-format boundary; no general JSON object model is exposed.

// Why a collection file was refused or a collection could not be written (shown to the player).
inline constexpr std::string_view InvalidCollectionFile = "Invalid or unsupported collection file.";

// One collection file:
// {"format": "YOUMU collection", "version": 1, "name": "...",
//  "charts": [{"sha256": "...", "title": "...", "artist": "...", "pattern": "..."}]}
// The label members of a chart are optional. The id of the result is 0. Nothing when the file is invalid or of
// another version.
[[nodiscard]] std::optional<SongFavoriteFolder> ReadSongCollectionJson(std::string_view source);
// The file's text, or nothing when the collection cannot be written (IsValidSongCollection refuses it).
[[nodiscard]] std::optional<std::string> WriteSongCollectionJson(const SongFavoriteFolder &collection);

// favorites.json of earlier versions: folder names with lowercase absolute pattern paths (UTF-8).
struct LegacyFavoriteFolder
{
    std::wstring name;
    std::vector<std::string> patternPaths;
};
// Nothing when the file is invalid.
[[nodiscard]] std::optional<std::vector<LegacyFavoriteFolder>> ReadLegacyFavoritesJson(std::string_view source);

// A collection can be written when its name is a collection name, every key is a lowercase chart hash and every
// text converts to UTF-8.
[[nodiscard]] bool IsValidSongCollection(const SongFavoriteFolder &collection);
// Every collection is valid, ids are unique and below nextId, and no two names are the same.
[[nodiscard]] bool AreValidSongFavorites(const SongFavoritesValues &values);

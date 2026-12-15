#pragma once
#include "Catalog/SongCatalog.h"
#include <string>
#include <variant>

enum class Failure
{
    InvalidName,
    ExistingFolder,
    InvalidMetadata,
    WriteFailed
};
// A creation that wrote nothing it keeps (a name or folder the user can change, metadata that cannot be saved, a
// write the disk refused), with the detail the editor shows.
struct CreationFailure
{
    Failure reason{};
    std::string detail;
};
// Only metadata is taken from the draft. Notes, timing commands and YME
// automation are empty; the chosen song's YMM remains shared and untouched.
// A refusal or a failed write is returned; a failed write first removes what it made.
[[nodiscard]] std::variant<SongCatalogPattern, CreationFailure> TryCreate(const std::filesystem::path &songsRoot,
                                                                         const SongCatalogEntry &song,
                                                                         const PatternDocument &metadata);

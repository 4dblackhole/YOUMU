#pragma once
#include "Catalog/SongCatalog.h"
#include <stdexcept>
#include <utility>
#include <variant>

enum class Failure
{
    InvalidName,
    ExistingFolder,
    InvalidMetadata
};
// A creation refused before anything was written (a name or folder the user can change, metadata that
// cannot be saved), with the detail the editor shows.
struct CreationFailure
{
    Failure reason{};
    std::string detail;
};
class Error final : public std::runtime_error
{
  public:
    Error(Failure failure, std::string detail) : std::runtime_error(std::move(detail)), reason(failure)
    {
    }
    explicit Error(CreationFailure failure) : Error(failure.reason, std::move(failure.detail))
    {
    }
    Failure reason;
};
// Only metadata is taken from the draft. Notes, timing commands and YME
// automation are empty; the chosen song's YMM remains shared and untouched.
// A refusal is returned; a failed write throws after removing what it made.
[[nodiscard]] std::variant<SongCatalogPattern, CreationFailure> TryCreate(const std::filesystem::path &songsRoot,
                                                                         const SongCatalogEntry &song,
                                                                         const PatternDocument &metadata);
// TryCreate that throws a refusal as Error.
[[nodiscard]] SongCatalogPattern Create(const std::filesystem::path &songsRoot,
                                                            const SongCatalogEntry &song,
                                                            const PatternDocument &metadata);

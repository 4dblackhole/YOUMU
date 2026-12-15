#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// A value, or why there is none (Rust's Result<T, String>). The built-in asset code reports its expected failures
// (a damaged pack, a cache that cannot be written) this way; it throws nothing on its install path.
template <typename T> struct AssetResult
{
    std::optional<T> value;
    std::string error; // Why value is empty; empty when it is not.

    [[nodiscard]] static AssetResult Success(T found) { return {std::move(found), {}}; }
    [[nodiscard]] static AssetResult Failure(std::string why) { return {std::nullopt, std::move(why)}; }
};

// One file of the executable's RCDATA pack: where its bytes lie in the pack.
struct AssetPackEntry
{
    std::filesystem::path relativePath;
    std::uint64_t offset{};
    std::uint64_t size{};
};

// The pack (GenerateAssetPack.ps1 writes it), all integers little-endian:
//   "FDRPAK01", uint32 version (1), uint32 entry count (1..16384),
//   then per entry: uint32 path byte count, the UTF-8 relative path, uint64 offset, uint64 size
//   (offset and size lie inside the pack).
// Returns the entries, or says which part of a damaged pack is wrong.
[[nodiscard]] AssetResult<std::vector<AssetPackEntry>> ParseAssetPack(std::span<const std::byte> bytes);

// What is wrong with a path that must stay inside an asset root (relative, no "." or ".." part), or nothing.
[[nodiscard]] std::optional<std::string_view> FindAssetPathProblem(const std::filesystem::path &path);

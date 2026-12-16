#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

// Why a file has no hash, in the words an import error shows. A file may be moved, deleted or locked at any time, so
// this is a value. Only a broken system SHA-256 provider throws (std::runtime_error), as a lost device does.
struct HashFailure
{
    std::string message;
};

// A chart's identity outside its path: the SHA-256 of the pattern file's bytes as 64 lowercase hex
// digits. Collections keep charts by it so a shared collection finds the same charts in another
// player's Songs folder. Editing the file gives it a new hash.
[[nodiscard]] std::string ChartBytesHash(std::string_view bytes);
// The hash of a chart file's bytes, or empty when the file cannot be opened or read (it may have been moved or
// deleted).
[[nodiscard]] std::optional<std::string> TryChartFileHash(const std::filesystem::path &path);
// An audio file's identity, in the same form: the SHA-256 of its bytes, read in chunks. Nothing writes it
// into song files (FMT-01); the osu! import names the song folders it creates with it.
[[nodiscard]] std::variant<std::string, HashFailure> AudioFileHash(const std::filesystem::path &path);
// 64 hex digits, either case.
[[nodiscard]] bool IsChartHash(std::string_view text) noexcept;

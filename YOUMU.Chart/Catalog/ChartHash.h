#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

// Why a file has no hash, in the words an import error shows. A file may be moved, deleted or locked at any time, and
// the system SHA-256 provider may fail, so this is a value.
struct HashFailure
{
    std::string message;
};

// A chart's identity outside its path: the SHA-256 of the pattern file's bytes as 64 lowercase hex
// digits. Collections keep charts by it so a shared collection finds the same charts in another
// player's Songs folder. Editing the file gives it a new hash. Nothing when the system SHA-256 provider fails.
[[nodiscard]] std::optional<std::string> ChartBytesHash(std::string_view bytes);
// The hash of a chart file's bytes, or empty when the file cannot be opened or read (it may have been moved or
// deleted) or the system SHA-256 provider fails.
[[nodiscard]] std::optional<std::string> TryChartFileHash(const std::filesystem::path &path);
// An audio file's identity, in the same form: the SHA-256 of its bytes, read in chunks. Nothing writes it
// into song files (FMT-01); the osu! import names the song folders it creates with it.
[[nodiscard]] std::variant<std::string, HashFailure> AudioFileHash(const std::filesystem::path &path);
// The chart version a record keeps (DATA-01.15): which pattern and effect bytes a play played. It is the SHA-256 of
// the pattern file's hash and the effect file's (ChartBytesHash), so any byte of either file gives a new version; a
// pattern without an effect file has its own. Nothing when the system SHA-256 provider fails.
[[nodiscard]] std::optional<std::string> ChartVersionOf(std::string_view patternHash,
                                                       std::optional<std::string_view> effectHash);
// Counts the changes to what a .osu file plays as: its bytes stay the same when the reading rules change (the
// OsuTaikoConverter library's ReadOsuChart). Raise it with a change that gives a file another play; the records before it
// then belong to an earlier version, as after an edit. One that gives other notes also raises DifficultyNotesRevision.
inline constexpr std::uint32_t OsuReadingRevision = 1;
// The chart version of a .osu file by its hash (ChartBytesHash), in the form ChartVersionOf gives. Nothing when the
// system SHA-256 provider fails.
[[nodiscard]] std::optional<std::string> OsuChartVersionOf(std::string_view osuHash);
// 64 hex digits, either case.
[[nodiscard]] bool IsChartHash(std::string_view text) noexcept;

#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

// Why a std::filesystem call failed, as the game reports it: "File system error <code>: <path>" (UTF-8).
// Callers use the error_code overloads, so no call throws.
[[nodiscard]] std::string FileSystemProblem(const std::error_code &error, const std::filesystem::path &path);

// The file's bytes, or nothing when it cannot be opened or read (it may be missing or locked).
[[nodiscard]] std::optional<std::string> ReadWholeFile(const std::filesystem::path &path);

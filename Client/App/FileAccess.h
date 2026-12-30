#pragma once
#include <filesystem>
#include <string>
#include <system_error>

// Why a std::filesystem call failed, as the game reports it: "File system error <code>: <path>" (UTF-8).
// Callers use the error_code overloads, so no call throws.
[[nodiscard]] std::string FileSystemProblem(const std::error_code &error, const std::filesystem::path &path);

#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <variant>

// The Windows dialog that asks for a folder. It blocks until it closes, over the window in front.
// The chosen folder, nothing when the player cancelled, or the error code (HRESULT) of a dialog that failed.
[[nodiscard]] std::variant<std::optional<std::filesystem::path>, long> AskForFolder(const std::wstring &title);

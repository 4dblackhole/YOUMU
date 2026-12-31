#pragma once
#include "App/FileAccess.h"
#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

// A folder only this owner uses, made under a given one with a name no other run has, and removed with its contents
// when the object goes. Empty until Create made it.
class TemporaryFolder final
{
  public:
    TemporaryFolder() = default;
    ~TemporaryFolder()
    {
        std::error_code ignored;
        if (!path_.empty())
            std::filesystem::remove_all(path_, ignored);
    }
    TemporaryFolder(const TemporaryFolder &) = delete;
    TemporaryFolder &operator=(const TemporaryFolder &) = delete;
    // Makes `<parent>/<prefix><number>-<retry><suffix>`. Why it could not be made, or nothing when it was: `allTaken`
    // when every name tried is there already.
    [[nodiscard]] std::optional<std::string> Create(const std::filesystem::path &parent, const std::wstring_view prefix,
                                                    const std::wstring_view suffix, std::string allTaken)
    {
        constexpr int Attempts = 100;
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        std::error_code error;
        for (int retry = 0; retry < Attempts; ++retry)
        {
            std::wstring name(prefix);
            name += std::to_wstring(nonce) + L"-" + std::to_wstring(retry);
            name += suffix;
            auto candidate = parent / name;
            if (std::filesystem::create_directory(candidate, error))
            {
                path_ = std::move(candidate);
                return std::nullopt;
            }
            if (error)
                return FileSystemProblem(error, candidate);
        }
        return allTaken;
    }
    [[nodiscard]] const std::filesystem::path &Path() const noexcept
    {
        return path_;
    }

  private:
    std::filesystem::path path_;
};

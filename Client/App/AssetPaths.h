#pragma once

#include "App/SkinSetSelection.h"

#include <filesystem>

// Runtime asset paths are centralized here so source code does not duplicate
// directory strings when the asset layout changes. Skin paths read the skin selection the game client owns
// (YOUMUGame); callers pass the one they were lent. Folders outside the skin come from BuiltInAssets.

[[nodiscard]] inline std::filesystem::path EditorSound(const SkinSetSelection &skin, const std::filesystem::path &file)
{
    return skin.Resolve(std::filesystem::path(L"Editor") / file);
}
[[nodiscard]] inline std::filesystem::path Result(const SkinSetSelection &skin, const std::filesystem::path &file)
{
    return skin.Image("Result", file.generic_string());
}
[[nodiscard]] inline std::filesystem::path Loading(const SkinSetSelection &skin, const std::filesystem::path &file)
{
    return skin.Image("Loading", file.generic_string());
}
// Shared parts such as the white line icons under [Common] Icons.<name>.
[[nodiscard]] inline std::filesystem::path Common(const SkinSetSelection &skin, const std::filesystem::path &file)
{
    return skin.Image("Common", file.generic_string());
}
[[nodiscard]] inline std::filesystem::path InGame(
    const SkinSetSelection &skin, const std::filesystem::path& file)
{
    return skin.Image("InGame", file.generic_string());
}

// The sounds of the play screen itself, which no chart and no mode names (the failure sound).
[[nodiscard]] inline std::filesystem::path PlayScreenSound(const SkinSetSelection &skin, const std::filesystem::path &file)
{
    return skin.Resolve(std::filesystem::path(L"InGame") / L"Sounds" / file);
}

// Built-in hit sounds live in one skin folder per mode under HitSounds.
[[nodiscard]] inline std::filesystem::path ModeHitSound(
    const SkinSetSelection &skin, const std::wstring_view modeFolder,
    const std::filesystem::path& file)
{
    return skin.Resolve(
        std::filesystem::path(L"HitSounds") / modeFolder / file);
}

#pragma once

#include "App/SkinSetSelection.h"

#include <filesystem>
#include <string_view>

// Runtime asset paths are centralized here so source code does not duplicate
// directory strings when the asset layout changes. Skin paths read the skin selection the game client owns
// (YOUMUGame); callers pass the one they were lent. Folders outside the skin come from BuiltInAssets.

[[nodiscard]] inline std::filesystem::path EditorSound(const SkinSetSelection &skin, const std::string_view key)
{
    return skin.Sound("Editor", key);
}
// A picture of the chart editor under [Editor] of skin.ini.
[[nodiscard]] inline std::filesystem::path EditorImage(const SkinSetSelection &skin, const std::string_view key)
{
    return skin.Image("Editor", key);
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
[[nodiscard]] inline std::filesystem::path PlayScreenSound(const SkinSetSelection &skin, const std::string_view key)
{
    return skin.Sound("InGame", key);
}

// A mode's hit sound: <mode id>.<name> under [HitSounds] of skin.ini.
[[nodiscard]] inline std::filesystem::path HitSound(const SkinSetSelection &skin, const std::string_view key)
{
    return skin.Sound("HitSounds", key);
}

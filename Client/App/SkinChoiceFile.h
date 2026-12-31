#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The skin folder chosen for each place of the skin tree (App/SkinTree.h). A place that is not here follows the place
// above it.
using SkinChoices = std::map<std::string, std::wstring, std::less<>>;

// One place's new choice; without a skin the place follows the one above again.
struct SkinChoiceChange
{
    std::string place;
    std::optional<std::wstring> skin;
};

// Asset/Skins/skin.ini: the [Skin] section has one <place>=<skin folder> line for each choice. The player also edits it
// by hand, so a change reads the file again, touches only the lines of its own places and keeps every other byte, and a
// file that cannot be read or is not UTF-8 is never written.
class SkinChoiceFile final
{
  public:
    explicit SkinChoiceFile(std::filesystem::path path) noexcept : path_(std::move(path)) {}

    // Reads the choices; no file is no choice. Returns why the file cannot be used: the choices are then empty.
    [[nodiscard]] std::optional<std::string> Load();
    // Changes the file at once and takes the choices it then has, so edits made by hand meanwhile count as well.
    // Returns why it could not: the file and the choices stay.
    [[nodiscard]] std::optional<std::string> Change(std::span<const SkinChoiceChange> changes);

    [[nodiscard]] const SkinChoices &Choices() const noexcept { return choices_; }
    // The lines of the file in use that name no choice, for the log.
    [[nodiscard]] const std::vector<std::string> &Diagnostics() const noexcept { return diagnostics_; }

  private:
    void Use(std::string_view text);

    std::filesystem::path path_;
    SkinChoices choices_;
    std::vector<std::string> diagnostics_;
};

#pragma once
#include "SongSelectLayout.h"
#include "SongSelectUi.h"
#include <cstddef>
#include <optional>
#include <string>

// The band at the bottom: Back, the mode selector, Play options and Difficulty (where songs are played), the global options'
// gear, GO and the bubble above it that says why a song did not start. It reports what was pressed.
// The Canvas owns the nodes.
class SongSelectFooter final
{
  public:
    // playControls: whether the mode selector, Play options and Difficulty are here (they are not in the editor's song select).
    SongSelectFooter(PhantomCore::Visual2DNode &board, const SongSelectUi &ui, bool playControls);
    void Layout(const song_select::SongSelectFrame &frame);
    void RefreshTexts();
    // The gold count of options that differ from a plain play; hidden when there are none.
    void ShowChangedOptions(std::size_t count);
    // Why the last song did not start; empty hides the bubble.
    void ShowError(const std::wstring &error);
    void SetGoEnabled(bool enabled);
    // Whether the selected chart has a difficulty to show.
    void SetDifficultyEnabled(bool enabled);
    [[nodiscard]] bool HasPlayOptions() const noexcept { return playControls_.has_value(); }
    [[nodiscard]] bool IsBack(const PhantomCore::Action &action) const noexcept;
    [[nodiscard]] bool IsGo(const PhantomCore::Action &action) const noexcept;
    [[nodiscard]] bool IsOptions(const PhantomCore::Action &action) const noexcept;
    [[nodiscard]] bool IsPlayOptions(const PhantomCore::Action &action) const noexcept;
    [[nodiscard]] bool IsDifficulty(const PhantomCore::Action &action) const noexcept;
    // The id of the mode chosen in the selector.
    [[nodiscard]] std::optional<std::string> ChosenMode(const PhantomCore::Action &action) const;

  private:
    struct PlayControls
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> modeSelector;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> optionsButton;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> badge;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> badgeText;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> difficultyButton;
    };
    [[nodiscard]] static std::optional<PlayControls> CreatePlayControls(PhantomCore::Visual2DNode &board,
                                                                        const SongSelectUi &ui, bool wanted);
    static void LayoutBadge(const PlayControls &controls);

    const SongSelectUi ui_;
    PhantomCore::ImageLease gear_; // The options gear's image (see MusicSelectView::Parts).
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> bar_;
    const std::optional<PlayControls> playControls_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> optionButton_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> backButton_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> backLabel_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> goButton_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> goLabel_;
    // Launch failures appear in a bubble right above GO instead of inside the song details.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> error_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> errorLabel_;
};

#pragma once
#include "GameplayPauseAction.h"
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiFonts.h"
#include "Texts/TextCatalog.h"
#include <array>
#include <optional>
#include <chrono>
#include <string>

// Owns only the modal Canvas, focus and parameter editing. Session, judgement
// and audio changes remain in GameplaySessionController.
class GameplayPauseMenu final
{
  public:
    // skin, fonts: the game client's, which outlive every Scene and the menus they own.
    GameplayPauseMenu(PhantomCore::ScreenVisual2DManager &visuals, const TextCatalog &texts,
                      const SkinSetSelection &skin, const UiFonts &fonts)
        : visuals_(visuals), texts_(texts), skin_(skin), fonts_(fonts)
    {
    }
    ~GameplayPauseMenu()
    {
        Shutdown();
    }
    void Show(std::uint32_t width, std::uint32_t height, bool canResume, std::size_t measureCount);
    // Starts the Resume and Rewind values from a saved choice.
    void SetChoice(const GameplayPauseChoice &choice) noexcept;
    [[nodiscard]] const GameplayPauseChoice &Choice() const noexcept { return choice_; }
    // True once a value was changed in the menu, so an untouched saved choice is not rewritten.
    [[nodiscard]] bool ChoiceChanged() const noexcept { return choiceChanged_; }
    // The attempt's resources failed to load: Resume and Rewind stay off without the preparing band,
    // keep showing their values, and Retry is selected because it reloads.
    void SetPreparationFailed(bool failed);
    void Hide() noexcept;
    // The row that was activated, or nothing.
    [[nodiscard]] std::optional<GameplayPauseCommand::Any> Update(const PhantomCore::InputState &input);
    [[nodiscard]] std::optional<GameplayPauseCommand::Any> HandleKey(std::uint16_t virtualKey);
    void OnResize(std::uint32_t width, std::uint32_t height);
    void Shutdown() noexcept;

  private:
    void Build();
    void BuildRow(PhantomCore::Visual2DNode &parent, std::size_t index);
    void BuildSelector(PhantomCore::Visual2DNode &parent, std::size_t index);
    void RefreshRows();
    void AdjustValue(std::size_t index, int direction);
    // The last click decides: a row activates it, a stepper only changes its value.
    void ProcessActions(std::optional<GameplayPauseCommand::Any> &result);
    [[nodiscard]] GameplayPauseCommand::Any CommandOfRow(std::size_t row) const;
    void ProcessPointer(const PhantomCore::InputState &input);
    void AnimatePreparing();
    // Shrinks a value text the renderer measured wider than its cell ("128 bars"); RefreshRows starts it full size.
    void FitValues();
    [[nodiscard]] static float ValueTextSize() noexcept; // The value's full size, which RefreshRows starts from.
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    // The game client's; it outlives the menu (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiFonts> fonts_;         // The same.
    // The menu's skin images, leased by Build and ended in Shutdown after the Canvas whose sprites draw them. Each row's
    // name is one image with its icon (names), and another for the selected row (selectedNames).
    struct Images
    {
        PhantomCore::ImageLease backdrop, prepTrack, prepFill, row, rowSelected, stepper, stepperSelected;
        std::array<PhantomCore::ImageLease, 4> names, selectedNames;
    };
    Images images_;
    PhantomCore::ScreenCanvasHandle handle_;
    PhantomCore::Visual2DInputRouter router_;
    std::array<PhantomCore::NodeId, 4> rows_{}, frames_{}, names_{};
    std::array<PhantomCore::NodeId, 2> values_{}, previous_{}, next_{}, selectors_{};
    PhantomCore::NodeId rootId_{}, prepId_{}, prepPieceId_{};
    std::optional<PhantomCore::Point> lastPointer_;
    std::size_t focus_{}, maxMeasures_{4};
    GameplayPauseChoice choice_;
    std::uint32_t width_{}, height_{};
    std::uint64_t textRevision_{};
    bool visible_{}, canResume_{}, failed_{}, choiceChanged_{};
    std::chrono::steady_clock::time_point shownAt_{};
};

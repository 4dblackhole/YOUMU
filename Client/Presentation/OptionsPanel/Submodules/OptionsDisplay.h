#pragma once
#include "OptionsCategory.h"
#include "OptionsNumberBox.h"
#include "OptionsPercentSlider.h"
#include "Presentation/PositionDrag.h"
#include "SkinMixDialog.h"

#include <array>
#include <memory>

// Display: skin (with the window that chooses one for each place, SkinMixDialog), resolution, window mode, screen position, song text notation, chart difficulty, frame limit, key beam opacity
// and background brightness. Window options are applied to the window first and saved after; a failed save
// puts the window back.
class OptionsDisplay final : public OptionsCategory
{
  public:
    using OptionsCategory::OptionsCategory;

    [[nodiscard]] OptionsCategoryTitle Title() const override
    {
        return {"Display", "Icons.display", "Options.sections.Display"};
    }

    [[nodiscard]] std::vector<float> FieldHeights() const override;
    void Create() override;
    void Refresh() override;
    void Shutdown() noexcept override;
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action) override;
    [[nodiscard]] OptionsPointer ProcessPointer(const PhantomCore::InputState &input,
                                                std::optional<PhantomCore::Point> canvasPointer,
                                                PhantomCore::NodeId hoveredNode) override;
    [[nodiscard]] bool OwnsKeyboard() const noexcept override;
    void HandleKey(std::uint16_t virtualKey) override;
    void CancelKeyboardEdit() override;
    void AppendCombos(std::vector<PhantomCore::Visual2DNode *> &combos) const override;
    void OnToggle() override;
    void OnOpened() override;
    void OnClosed() override;
    void Update(double elapsedSeconds) override;
    [[nodiscard]] const PhantomCore::Visual2DNode *VisibleModal() const noexcept override;
    void EscapeModal() override;
    [[nodiscard]] bool ProcessModalInput(const PhantomCore::InputState &input,
                                         const PhantomCore::KeyboardResult &keys) override;
    [[nodiscard]] bool ProcessDismissed(const PhantomCore::Action &action) override;

  private:
    static constexpr std::size_t SliderCount = 2; // Key beam opacity, background brightness.

    void CreateSkinControls();
    void RefreshSkinSets();
    void OpenSkinMix();
    void CloseSkinMix() noexcept;
    void RefreshControls();
    bool SelectSkin(std::size_t index);
    void SelectWindowMode(std::size_t index);
    void SelectNotation(std::size_t index);
    void SelectDifficultyScale(std::size_t index);
    void SelectDifficultyGoal(std::size_t index);
    void SelectDifficultyType(std::size_t index);
    void SelectRenderRate(std::size_t index);

    // Resolution (OptionsDisplayResolution): a drop-down of the monitor's sizes (a size not in it shows as Custom)
    // and, under it, a width box (256..monitor width) and a height box (144..monitor height), drawer number boxes
    // (OptionsNumberBox): a box applies its side with the window's other side when its typing ends. A pick sets
    // both sides and drops a waiting step. The size the window took is saved; a failed save puts the window back.
    void CreateResolutionControls();
    void RefreshResolutionControls();
    void SelectResolution(std::size_t index);
    bool ProcessResolutionAction(const PhantomCore::Action &action);
    void ApplyResolution(PhantomCore::WindowResolution size);
    // The window's client size, or the saved one without a window.
    [[nodiscard]] PhantomCore::WindowResolution CurrentResolution() const;
    // The window's current width (side 0) or height (side 1) a resolution box shows.
    [[nodiscard]] double ShownSide(std::size_t side) const;
    // A value a resolution box hands back: that side with the window's other side.
    void ApplySide(std::size_t side, double value);

    // Screen position (OptionsDisplayPosition): a box with the monitor and the game picture inside it, X and Y
    // number fields and a Center button. Dragging the picture or entering a number moves the window when the
    // drag ends or Enter is pressed, and saves the position. Only a Borderless picture smaller than its monitor
    // moves.
    struct PositionView
    {
        PhantomCore::WindowResolution monitor, size;
        PhantomCore::WindowPosition position;
        bool adjustable{};
    };
    void CreatePositionControls();
    void RefreshPositionControls();
    [[nodiscard]] PositionView CurrentPosition() const;
    void ShowPosition(const PositionView &view, PhantomCore::WindowPosition position);
    bool ProcessPositionDrag(const PhantomCore::InputState &input, std::optional<PhantomCore::Point> canvasPointer,
                             PhantomCore::NodeId hoveredNode);
    bool ProcessPositionAction(const PhantomCore::Action &action);
    void StartPositionEdit(std::size_t axis);
    void EditPosition(std::uint16_t key);
    void ApplyPosition(std::optional<PhantomCore::WindowPosition> position);
    void EndPositionEdit();

    // Nodes of the options panel's Canvas, which owns them; Shutdown forgets them before the Canvas goes.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> skinLabel_, skinCombo_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> skinMix_; // Opens skinMixDialog_.
    std::vector<std::wstring> skinNames_;
    std::unique_ptr<SkinMixDialog> skinMixDialog_; // From its first opening until Shutdown.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> resolutionLabel_, resolutionCombo_;
    std::vector<PhantomCore::WindowResolution> resolutions_;
    std::array<OptionsNumberBox, 2> resolutionBoxes_{}; // Width, height.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> windowModeLabel_, windowModeCombo_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> notationLabel_, notationCombo_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> difficultyScaleLabel_, difficultyScaleCombo_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> difficultyGoalLabel_, difficultyGoalCombo_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> difficultyTypeLabel_, difficultyTypeCombo_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> renderRateLabel_, renderRateTabs_;
    std::array<OptionsPercentSlider, SliderCount> sliders_{};

    PhantomCore::Borrowed<PhantomCore::Visual2DNode> positionLabel_, positionBox_, positionMonitor_, positionPicture_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> positionCenter_;
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 2> positionFields_{}; // X, Y.
    std::optional<PositionDrag> positionDrag_;
    std::optional<std::size_t> positionEdit_; // The axis whose number is being typed.
    std::wstring positionDraft_;
    bool replacePositionDraft_{};
    float positionScale_{1}; // Box units per monitor pixel.
};

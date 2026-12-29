#pragma once
#include "Mode/ModeInputLayout.h"
#include "OptionsCategory.h"
#include <memory>

struct ModeKeyOverlay;

// Input: the restart key, then each mode's keys. A mode registered with a key overlay edits its keys in one
// centred modal opened from its card; another mode edits each binding slot on its own row. A key is captured
// on the next key press and saved at once.
class OptionsInput final : public OptionsCategory
{
  public:
    using OptionsCategory::OptionsCategory;

    [[nodiscard]] OptionsCategoryTitle Title() const override
    {
        return {"Input", "Icons.keyboard", "Options.sections.Input"};
    }

    void Load() override;
    [[nodiscard]] std::vector<float> FieldHeights() const override;
    void Create() override;
    void Refresh() override;
    void Shutdown() noexcept override;
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action) override;
    // A key settings dialog closed by the layer (a Scene leaving) ends a key wait in it.
    [[nodiscard]] bool ProcessDismissed(const PhantomCore::Action &action) override;
    [[nodiscard]] bool OwnsKeyboard() const noexcept override
    {
        return captureRow_.has_value() || capturingRestartKey_;
    }
    void HandleKey(std::uint16_t virtualKey) override;
    void CancelKeyboardEdit() override;
    void OnToggle() override;
    void OnSkinChanged() override;
    void OnStatusChanged() override;
    [[nodiscard]] const PhantomCore::Visual2DNode *VisibleModal() const noexcept override;
    void EscapeModal() override;
    void UpdateModal(PhantomCore::NodeId hoveredNode) override;

  private:
    struct KeyRow
    {
        std::string mode, binding, displayName;
        std::size_t slot{};
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> label, button;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> clear;
        // Whether the slot holds a key, as last drawn; the clear button needs one.
        bool assigned{};
    };
    // The key rows of a mode with an overlay are children of its modal.
    struct KeyOverlay
    {
        // style-allow(raw-pointer-member): static table
        const ModeKeyOverlay *description{};
        std::string mode;
        // The leased skin image of each face (same order as faces); declared before the modal, whose nodes draw them,
        // so the nodes go first.
        std::vector<PhantomCore::ImageLease> faceImages;
        // The engine dialog frame; it owns scrim, panel and the nodes in the panel. Held by pointer: the overlays
        // live in a vector and a frame stays where the layer keeps it.
        std::unique_ptr<PhantomCore::Modal> modal;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> scrim, panel, close, status, statusIcon, title;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> open, openTitle, openSummary;
        std::vector<PhantomCore::Borrowed<PhantomCore::Visual2DNode>> faces;
        std::size_t firstRow{}, rowCount{};
    };

    void CreateRestartKeyControl();
    void CreateKeyOverlay(const ModeInputLayout &layout, const ModeKeyOverlay &description);
    // The parts of one overlay, in the order CreateKeyOverlay makes them.
    void CreateKeyCard(KeyOverlay &overlay, const ModeInputLayout &layout, const std::string &prefix);
    void CreateKeyModal(KeyOverlay &overlay, const std::string &prefix);
    void CreateKeyStatus(KeyOverlay &overlay, const std::string &prefix);
    void CreateKeyFaces(KeyOverlay &overlay, const ModeKeyOverlay &description, std::size_t columns, float width,
                        const std::string &prefix);
    void CreateKeySlots(KeyOverlay &overlay, const ModeInputLayout &layout, float width);
    void RefreshRestartKeyControl();
    void RefreshKeyControls();
    void RefreshKeyOverlay(KeyOverlay &overlay);
    void RefreshKeyImages();
    void ShowKeyOverlay(KeyOverlay &overlay);
    void HideKeyOverlays() noexcept;
    [[nodiscard]] KeyOverlay *VisibleKeyOverlay() noexcept;
    [[nodiscard]] const KeyOverlay *VisibleKeyOverlay() const noexcept;
    bool ProcessOverlayAction(KeyOverlay &overlay, const PhantomCore::Action &action);
    void StartCapture(std::size_t row);
    void CaptureKey(std::uint16_t key);
    // The restart key may be neither a play key of any mode nor a fixed game control.
    void CaptureRestartKey(std::uint16_t key);

    std::vector<ModeInputLayout> inputLayouts_;
    // The rows, overlays and labels hold nodes of the options panel's Canvas, which owns them; Shutdown forgets
    // them before the Canvas goes. The overlays come before the rows: an overlay's modal owns the nodes of its rows,
    // so the rows' borrows end first when the category goes without Shutdown (a constructor that throws).
    std::vector<KeyOverlay> keyOverlays_;
    std::vector<KeyRow> keyRows_;
    std::vector<PhantomCore::Borrowed<PhantomCore::Visual2DNode>> modeLabels_;
    std::optional<std::size_t> captureRow_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> restartKeyLabel_, restartKeyButton_;
    bool capturingRestartKey_{};
};

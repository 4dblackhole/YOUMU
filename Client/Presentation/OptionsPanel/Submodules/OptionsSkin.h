#pragma once
#include "OptionsGroup.h"
#include "OptionsHeading.h"
#include "SkinMixDialog.h"

#include <memory>
#include <string>
#include <vector>

// Visual's skin: the list that changes the whole skin and, under it, the button of the window that chooses one for each
// place (SkinMixDialog).
class OptionsSkin final : public OptionsGroup
{
  public:
    using OptionsGroup::OptionsGroup;

    [[nodiscard]] std::vector<float> FieldHeights() const override;
    void Create() override;
    void Refresh() override;
    void Update(double elapsedSeconds) override;
    void Shutdown() noexcept override;
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action) override;
    [[nodiscard]] bool ProcessDismissed(const PhantomCore::Action &action) override;
    void AppendCombos(std::vector<PhantomCore::Visual2DNode *> &combos) const override;
    void OnToggle() override;
    void OnOpened() override;
    void OnClosed() override;

    // The window of the places.
    [[nodiscard]] bool OwnsKeyboard() const noexcept override;
    [[nodiscard]] const PhantomCore::Visual2DNode *VisibleModal() const noexcept override;
    void EscapeModal() override;
    [[nodiscard]] bool ProcessModalInput(const PhantomCore::InputState &input,
                                         const PhantomCore::KeyboardResult &keys) override;

  private:
    void OpenMix();
    void CloseMix() noexcept;
    bool SelectSkin(std::size_t index);

    OptionsHeading heading_;
    // Nodes of the options panel's Canvas, which owns them; Shutdown forgets them before the Canvas goes.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> combo_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> mix_; // Opens mixDialog_.
    std::vector<std::wstring> names_;
    std::unique_ptr<SkinMixDialog> mixDialog_; // From its first opening until Shutdown.
};

#pragma once
#include "OptionsCategory.h"
#include "OptionsSongFolders.h"

// General: the description language and the Songs folders.
class OptionsGeneral final : public OptionsCategory
{
  public:
    explicit OptionsGeneral(OptionsContext &context) : OptionsCategory(context), folders_(context) {}

    [[nodiscard]] OptionsCategoryTitle Title() const override
    {
        return {"General", "Icons.settings", "Options.sections.General"};
    }

    [[nodiscard]] std::vector<float> FieldHeights() const override;
    void Create() override;
    void Refresh() override;
    void Update(double elapsedSeconds) override;
    void Shutdown() noexcept override;
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action) override;
    [[nodiscard]] bool ProcessDismissed(const PhantomCore::Action &action) override;
    void AppendCombos(std::vector<PhantomCore::Visual2DNode *> &combos) const override;
    [[nodiscard]] bool ScrollAt(PhantomCore::Point pointer, float wheel) override;
    void OnToggle() override;
    void OnClosed() override;

    // The window of one Songs folder.
    [[nodiscard]] bool OwnsKeyboard() const noexcept override;
    [[nodiscard]] const PhantomCore::Visual2DNode *VisibleModal() const noexcept override;
    void EscapeModal() override;
    [[nodiscard]] bool ProcessModalInput(const PhantomCore::InputState &input,
                                         const PhantomCore::KeyboardResult &keys) override;
    [[nodiscard]] std::optional<PhantomCore::NodeId> TakeFocusRequest() noexcept override;

  private:
    void CreateLanguageControls();
    // False for an index the catalogue does not have; the action then stays unhandled.
    bool SelectLanguage(std::size_t index);
    void CloseDialog() noexcept;

    // Nodes of the options panel's Canvas, which owns them; Shutdown forgets them before the Canvas goes.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> languageLabel_, languageCombo_;
    OptionsSongFolders folders_;
    PhantomCore::Size screen_{}; // The Canvas's size the window was laid out for.
};

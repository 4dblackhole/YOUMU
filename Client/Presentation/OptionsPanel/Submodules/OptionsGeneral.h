#pragma once
#include "OptionsCategory.h"

// General: the description language and the Songs folder new songs go to (its path, Browse and the default folder). The
// other Songs folders of Option.ini stay as they are.
class OptionsGeneral final : public OptionsCategory
{
  public:
    using OptionsCategory::OptionsCategory;

    [[nodiscard]] OptionsCategoryTitle Title() const override
    {
        return {"General", "Icons.settings", "Options.sections.General"};
    }

    [[nodiscard]] std::vector<float> FieldHeights() const override;
    void Create() override;
    void Refresh() override;
    void Shutdown() noexcept override;
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action) override;
    void AppendCombos(std::vector<PhantomCore::Visual2DNode *> &combos) const override;

  private:
    void CreateLanguageControls();
    void CreateSongsControls();
    void RefreshSongsControls();
    // False for an index the catalogue does not have; the action then stays unhandled.
    bool SelectLanguage(std::size_t index);
    void ChooseSongsFolder();
    // Puts new songs at `path` (empty: the game's own folder), or says why not.
    void PlaceNewSongs(std::filesystem::path path);

    // Nodes of the options panel's Canvas, which owns them; Shutdown forgets them before the Canvas goes.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> languageLabel_, languageCombo_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> songsLabel_, songsField_, songsBrowse_, songsDefault_;
};

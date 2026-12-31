#pragma once
#include "OptionsCategory.h"
#include "Presentation/UiModal.h"
#include "SkinMixChoices.h"
#include "SkinMixModel.h"
#include "SkinMixTree.h"

#include <cstddef>
#include <span>

// The window that chooses a skin for each place of the skin tree. On the left the tree with the skin each place shows
// (SkinMixTree); on the right the skins to choose from for the place chosen there, and under them the places right below
// it, each with a list of its own (SkinMixChoices). A choice is used and saved at once. Reset lets the chosen place and
// all below it follow again. The dialog is what changes: it takes the input, moves the model to another place and saves
// the choices; the two sides draw the model and say what the player asked.
class SkinMixDialog final
{
  public:
    // context: the options panel's, which outlives its categories and so this window.
    explicit SkinMixDialog(OptionsContext &context);
    SkinMixDialog(const SkinMixDialog &) = delete;
    SkinMixDialog &operator=(const SkinMixDialog &) = delete;

    void Open();
    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept { return modal_.IsVisible(); }
    [[nodiscard]] const PhantomCore::Visual2DNode *Panel() const noexcept;
    void RefreshTexts();
    // Once in each Update while it is open: the rows in view, their pictures and the sounds.
    void Update(double elapsedSeconds);
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action);
    // Enter and Escape: both close it, as every choice is already in use.
    void ProcessInput(const PhantomCore::InputState &input, const PhantomCore::KeyboardResult &keys);
    [[nodiscard]] bool WasDismissed(const PhantomCore::Action &action) const noexcept
    {
        return modal_.WasDismissed(action);
    }

  private:
    void Layout();
    void FollowRows();
    void ChoosePlace(std::size_t place);
    void Choose(const SkinChoiceChange &choice);
    void Reset();
    void Save(std::span<const SkinChoiceChange> changes);
    [[nodiscard]] bool ProcessClick(PhantomCore::NodeId source);

    PhantomCore::Borrowed<OptionsContext> context_;
    // Before the two sides, which read it until they go.
    SkinMixModel model_;
    UiModal modal_;
    SkinMixTree tree_;
    SkinMixChoices choices_;
};

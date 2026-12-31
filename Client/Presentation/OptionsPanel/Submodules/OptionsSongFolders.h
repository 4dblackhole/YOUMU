#pragma once
#include "OptionsCategory.h"
#include "SongFolderDialog.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The player's Songs folders in General: one row each, with a star (new songs go to the golden one), the name over the
// place, a pencil (SongFolderDialog) and an ✕ that takes the folder off the list and leaves its files; under them Add
// and the two arrows that move the chosen row. The list grows to VisibleRows rows and then scrolls inside itself, so
// the buttons stay beside it.
class OptionsSongFolders final
{
  public:
    static constexpr std::size_t VisibleRows = 6;

    // context: the options panel's, which outlives its categories.
    explicit OptionsSongFolders(OptionsContext &context) : context_(context) {}
    OptionsSongFolders(const OptionsSongFolders &) = delete;
    OptionsSongFolders &operator=(const OptionsSongFolders &) = delete;

    // The height of the list and its buttons under their caption, for as many folders as there are now.
    [[nodiscard]] float ControlHeight() const;
    // `top` is the field's, below the body's top.
    void Create(float top);
    // Puts everything where the body's height now has it.
    void Place();
    void Refresh();
    void Shutdown() noexcept;
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action);
    // The wheel over a list that scrolls is the list's, also at its ends.
    [[nodiscard]] bool ScrollAt(PhantomCore::Point pointer, float wheel);
    [[nodiscard]] SongFolderDialog *Dialog() const noexcept { return dialog_.get(); }
    // After the dialog took an action or a key: its saved folder becomes the chosen row.
    void FollowDialog();

  private:
    // The nodes of one row; a folder that goes hides its row, and the next one takes it up.
    struct Row
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> box, star, starIcon, name, place, edit, remove, removeIcon;
    };
    [[nodiscard]] const SongFolders &Folders() const noexcept { return context_->Settings().Values().songFolders; }
    [[nodiscard]] static std::size_t ShownRows(std::size_t folders) noexcept;
    [[nodiscard]] PhantomCore::ScrollViewComponent &View() const;
    void CreateButtons();
    void CreateRow();
    void PlaceRows();
    void ShowRow(std::size_t index);
    void ShowArrows();
    // The buttons of the row at `index`; false for an action of another.
    [[nodiscard]] bool ProcessRow(std::size_t index, const PhantomCore::Action &action);
    void Save(const SongFolders &folders);
    void Remove(std::size_t index);
    void MoveChosen(int step);
    void Choose(std::optional<std::size_t> index);

    PhantomCore::Borrowed<OptionsContext> context_; // The panel, which owns the category this is part of.
    // Nodes of the options panel's Canvas, which owns them; Shutdown forgets them before the Canvas goes.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> label_, frame_, view_, add_, up_, down_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> addIcon_, upIcon_, downIcon_;
    std::vector<Row> rows_; // As many as there ever were folders.
    std::unique_ptr<SongFolderDialog> dialog_; // From Create until Shutdown.
    std::optional<std::size_t> chosen_; // The row the arrows move.
    float top_{};
};

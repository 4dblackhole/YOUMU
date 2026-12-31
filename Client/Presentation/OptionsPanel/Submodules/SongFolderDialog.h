#pragma once
#include "OptionsCategory.h"
#include "Presentation/UiModal.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>

// The window that adds a Songs folder or changes one: its name, its place with Browse, Cancel and OK. What is typed is
// checked against the player's other folders as it changes (SongFolders): OK takes only what the list takes, and why not
// stands beside it. A place that is chosen gives the folder its name until the player types one.
class SongFolderDialog final
{
  public:
    // context: the options panel's, which outlives its categories and so this window.
    explicit SongFolderDialog(OptionsContext &context);
    SongFolderDialog(const SongFolderDialog &) = delete;
    SongFolderDialog &operator=(const SongFolderDialog &) = delete;

    // For a new folder, or the one at `index`.
    void Open(std::optional<std::size_t> index);
    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept { return modal_.IsVisible(); }
    [[nodiscard]] const PhantomCore::Visual2DNode *Panel() const noexcept;
    void RefreshTexts();
    // Fits the window to the Canvas's size now.
    void Layout();
    // The name field to give the keyboard focus, once after it opens and after a place was chosen.
    [[nodiscard]] std::optional<PhantomCore::NodeId> TakeFocusRequest() noexcept;
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action);
    // Enter and Escape that the name field did not take: OK and Cancel.
    void ProcessInput(const PhantomCore::InputState &input, const PhantomCore::KeyboardResult &keys);
    [[nodiscard]] bool WasDismissed(const PhantomCore::Action &action) const noexcept { return modal_.WasDismissed(action); }
    // The place in the list of the folder OK saved, once.
    [[nodiscard]] std::optional<std::size_t> TakeSaved() noexcept;

  private:
    struct Draft
    {
        SongFolders folders;
        std::optional<SongFolderProblem> problem;
    };
    // The player's folders with what stands in the window; nothing while no place was chosen.
    [[nodiscard]] std::optional<Draft> Try() const;
    [[nodiscard]] std::wstring Name() const;
    void ShowPlace();
    // OK and the reason beside it, as the window's contents have them now.
    void ShowProblem();
    void ShowError(std::wstring_view text);
    void Browse();
    void Submit();
    void RequestFocus() noexcept;

    PhantomCore::Borrowed<OptionsContext> context_; // The panel, which owns the category that opens this.
    UiModal modal_;
    // Nodes of the modal's body, which owns them.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> nameCaption_, name_, placeCaption_, place_, browse_, error_;
    std::optional<std::size_t> index_; // None adds a folder.
    std::optional<std::filesystem::path> path_; // As Option.ini keeps it (SongFolder); none before one is chosen.
    std::optional<PhantomCore::NodeId> focusRequest_;
    std::optional<std::size_t> saved_;
    // After the Windows dialog: the key that closed it is not also this window's.
    bool waitRelease_{};
};

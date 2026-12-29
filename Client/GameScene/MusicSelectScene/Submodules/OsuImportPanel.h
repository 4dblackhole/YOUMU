#pragma once
#include "EditorOsuImport.h"
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include "Texts/TextCatalog.h"
#include <cstdint>
#include <optional>
#include <utility>
#include <variant>

// What the user answered in the difficulty list: the difficulties to import, or Cancel.
struct OsuImportCancelled {};
struct OsuImportChosen
{
    std::vector<std::size_t> indices; // Into the scanned difficulties, in list order; never empty.
};
using OsuImportChoice = std::variant<OsuImportCancelled, OsuImportChosen>;

// Modal list of the difficulties found in an osu! song folder. Difficulties that can be imported
// start checked; the others show why they cannot and stay unchecked.
// While the converter runs (and while the chosen ones are placed) the same panel shows the progress: a bar that fills
// by the files done, the count, the current file and Cancel (Esc) (rhythmgameUI redesign `#ov-osuConvert`).
class OsuImportPanel final
{
  public:
    // theme: the game client's, which outlives every view and so this panel.
    explicit OsuImportPanel(const UiTheme &theme) noexcept : theme_(theme), fonts_(theme.Fonts()) {}
    OsuImportPanel(const OsuImportPanel &) = delete;
    OsuImportPanel &operator=(const OsuImportPanel &) = delete;
    void Initialize(PhantomCore::Visual2DCanvas &canvas, const TextCatalog &texts);
    void Shutdown() noexcept;
    void Open(std::wstring folder, std::vector<OsuImportDifficulty> difficulties);
    // Shows or updates the progress state; Open replaces it with the list.
    void ShowProgress(const std::wstring &folder, const OsuImportProgress &progress);
    void HideProgress() noexcept;
    [[nodiscard]] bool ShowsProgress() const noexcept { return progress_ && IsVisible(); }
    // True once after Cancel was pressed in the progress state.
    [[nodiscard]] bool TakeCancel() noexcept { return std::exchange(cancelRequested_, false); }
    // Closing an open list without an answer counts as Cancel, so its owner always learns the
    // import ended and can drop the converted files.
    void Close() noexcept;
    void SetViewport();
    void RefreshTexts();
    [[nodiscard]] bool IsVisible() const noexcept { return modal_ && modal_->IsOpen(); }
    // As PlayOptionsPanel::Revision.
    [[nodiscard]] std::uint64_t Revision() const noexcept { return revision_; }
    bool ProcessAction(const PhantomCore::Action &action);
    void ProcessInput(const PhantomCore::InputState &input, std::optional<PhantomCore::Point> pointer);
    [[nodiscard]] std::optional<OsuImportChoice> TakeChoice();

  private:
    PhantomCore::Visual2DNode &Button(PhantomCore::Visual2DNode &parent, std::string name);
    void Layout();
    void LayoutProgress(float width);
    void ShowListParts(bool shown);
    void RefreshRows();
    void RefreshStatus();
    void MoveList(int delta);
    // Checks or unchecks a ready difficulty (the check box or anywhere on its name row).
    void ToggleChecked(std::size_t index);
    void AnswerImport();
    void AnswerCancel();
    void Finish(OsuImportChoice choice);
    [[nodiscard]] std::wstring RowText(const OsuImportDifficulty &difficulty) const;
    PhantomCore::Borrowed<const UiTheme> theme_;
    PhantomCore::Borrowed<const UiFonts> fonts_; // theme_'s.
    // Borrowed at Initialize from MusicSelectView, which keeps the Canvas (owner of these nodes) and the texts
    // until it calls Shutdown.
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    // The engine dialog frame from Initialize until Shutdown; it owns the nodes below.
    std::optional<PhantomCore::Modal> modal_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> overlay_, panel_, title_, folder_, list_, status_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> import_, cancel_, previous_, next_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> barTrack_, barFill_, count_;
    // The running step shown instead of the list, or none while the list (or nothing) is shown.
    std::optional<OsuImportProgress> progress_;
    bool cancelRequested_{};
    std::vector<std::pair<PhantomCore::NodeId, std::size_t>> rowIds_, checkIds_;
    std::vector<OsuImportDifficulty> difficulties_;
    std::vector<bool> checked_;
    std::optional<OsuImportChoice> choice_;
    std::optional<std::size_t> selected_;
    std::wstring folderName_;
    std::size_t first_{};
    bool waitRelease_{};
    std::uint64_t revision_{};
};

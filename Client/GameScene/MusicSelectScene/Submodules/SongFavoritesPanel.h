#pragma once
#include "SongFavorites.h"
#include "PhantomCore.h"
#include "Presentation/UiNameDialog.h"
#include "Texts/TextCatalog.h"
#include <functional>
#include <cstdint>
#include <optional>

// Asks for a collection file: an existing one to import (save false) or where to export
// (save true, starting from the suggested file name). Empty when the player cancels.
using CollectionFilePicker =
    std::function<std::optional<std::filesystem::path>(bool save, const std::wstring &suggestedName)>;

class SongFavoritesPanel final
{
  public:
    // canvas, texts, skin, theme: borrowed from MusicSelectView until Shutdown. visuals may be null (tests).
    void Initialize(PhantomCore::Visual2DCanvas &canvas, const TextCatalog &texts, const SkinSetSelection &skin,
                    const UiTheme &theme, PhantomCore::ScreenVisual2DManager *visuals);
    void Shutdown() noexcept;
    // chartHash is the selected pattern's (empty without one or when it has no hash); label goes into
    // collection files. known labels fill charts that do not have one yet, so exported files name them.
    void Open(const SongFavorites &favorites, std::optional<std::string> chartHash, SongCollectionChart label,
              std::wstring name,
              const std::map<std::string, SongCollectionChart> &known = {});
    void Close() noexcept;
    void SetViewport();
    void RefreshTexts();
    [[nodiscard]] bool IsVisible() const noexcept { return modal_ && modal_->IsOpen(); }
    // As PlayOptionsPanel::Revision.
    [[nodiscard]] std::uint64_t Revision() const noexcept { return revision_; }
    bool ProcessAction(const PhantomCore::Action &action);
    // keys: what the screen's keyboard router took this Update (a focused name field keeps Escape and Enter).
    void ProcessInput(const PhantomCore::InputState &input, const PhantomCore::KeyboardResult &keys,
                      std::optional<PhantomCore::Point> pointer);
    // The name dialog's field to give the keyboard focus, once after it opens.
    [[nodiscard]] std::optional<PhantomCore::NodeId> TakeFocusRequest() noexcept;
    [[nodiscard]] std::optional<SongFavoritesValues> TakeApplied();
    void ShowError(std::string error);
    // Replaces the Windows file dialogs; tests answer without a window.
    void SetFilePicker(CollectionFilePicker picker) { picker_ = std::move(picker); }

  private:
    PhantomCore::Visual2DNode &Button(PhantomCore::Visual2DNode &parent, std::string name);
    void Layout();
    void RefreshRows();
    // Asks for a folder's name in the name dialog; the answer comes back as one of its actions.
    void EditName(bool create);
    // Creates or renames with the name the dialog took.
    // A name the dialog handed on: refused there with its reason, or taken (ApplyName) and the dialog closed.
    void TakeName(std::wstring name);
    void ApplyName(std::wstring name);
    // The set picker's answer, or the Windows file dialog's without one. Nothing when the player cancelled or the
    // dialog failed (its error is shown).
    [[nodiscard]] std::optional<std::filesystem::path> PickFile(bool save, const std::wstring &suggestedName);
    void ImportCollection();
    void ExportCollection();
    // The chosen collection in the draft; null without one.
    [[nodiscard]] const SongFavoriteFolder *Selected() const noexcept;
    // Chooses the first collection, or none when the draft is empty.
    void SelectFirst() noexcept;
    void ShowSelected();
    void MoveList(int delta);
    // Puts the selected chart in a folder or takes it out (the check box or anywhere on the folder's name row).
    void ToggleMember(std::uint64_t id);
    // Borrowed at Initialize from MusicSelectView, which keeps the Canvas (owner of these nodes) and the texts
    // until it calls Shutdown.
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    // The engine dialog frame from Initialize until Shutdown; it owns the nodes below.
    std::optional<PhantomCore::Modal> modal_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> overlay_, panel_, title_, pattern_, list_, status_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> create_, rename_, remove_, apply_, close_, previous_, next_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> import_, export_;
    std::vector<std::pair<PhantomCore::NodeId, std::uint64_t>> rowIds_, memberIds_;
    SongFavoritesValues draft_;
    std::optional<SongFavoritesValues> applied_;
    CollectionFilePicker picker_;
    std::optional<std::string> chartHash_; // The open pattern's; membership buttons need it.
    std::string error_;
    SongCollectionChart label_;
    std::wstring patternName_;
    std::optional<std::wstring> notice_; // The last import or export; none shows the hint.
    std::optional<std::uint64_t> selected_; // The chosen collection; none while there is none.
    std::size_t first_{};
    // From Initialize until Shutdown, above the panel.
    std::optional<UiNameDialog> nameDialog_;
    bool creating_{};
    // After a Windows file dialog: the key that closed it is not also the panel's.
    bool discardKeys_{}, waitRelease_{};
    std::uint64_t revision_{};
};

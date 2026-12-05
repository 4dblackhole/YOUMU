#pragma once
#include <optional>
#include "PhantomCore.h"
#include "Presentation/UiModal.h"
#include "SongFilter.h"
#include "Texts/TextCatalog.h"
#include <array>

// Song filters (UI-02): Game mode, then one row per filter with a switch, minimum and maximum (Tag has one
// field). Apply commits a validated copy; Cancel, ✕, Escape and hiding the Scene discard the edit.
class SongFilterPanel final
{
  public:
    // fonts: the game client's (or a test's), which outlives every view and so this panel.
    explicit SongFilterPanel(const UiFonts &fonts) noexcept : fonts_(fonts) {}
    SongFilterPanel(const SongFilterPanel &) = delete;
    SongFilterPanel &operator=(const SongFilterPanel &) = delete;
    // skin is read only here (the modal's icons).
    void Initialize(PhantomCore::Visual2DCanvas &canvas, const TextCatalog &texts, const SkinSetSelection &skin,
                    PhantomCore::ScreenVisual2DManager *visuals = nullptr);
    void Open(const SongFilter &filter, const SongCatalogLoadResult &catalog);
    void Close() noexcept;
    void Shutdown() noexcept;
    void SetViewport(std::uint32_t width, std::uint32_t height);
    void RefreshTexts();
    [[nodiscard]] bool IsVisible() const noexcept { return modal_ && modal_->IsVisible(); }
    bool ProcessAction(const PhantomCore::Action &action);
    // keysCaptured: a text field took this Update's keys (the Scene's keyboard router).
    void ProcessInput(const PhantomCore::InputState &input, bool keysCaptured);
    [[nodiscard]] std::optional<SongFilter> TakeApplied();

  private:
    static constexpr std::size_t FieldCount = SongFilterRangeCount * 2 + 1; // Range pairs, then the tag.
    // The range pairs hold numbers; the tag is text.
    [[nodiscard]] static constexpr bool IsNumberField(std::size_t field) noexcept { return field < SongFilterRangeCount * 2; }
    void Layout();
    void RefreshValues();
    void RefreshRows();
    void SynchronizeText();
    void TryApply();
    void Reset();
    [[nodiscard]] bool RowAvailable(std::size_t row) const noexcept;
    // The field whose text field sent action; empty for another source.
    [[nodiscard]] std::optional<std::size_t> FieldOf(const PhantomCore::Action &action) const;
    // Borrowed at Initialize from MusicSelectView, which keeps the Canvas (owner of these nodes) and the texts
    // until it calls Shutdown.
    PhantomCore::Visual2DCanvas *canvas_{};
    const TextCatalog *texts_{};
    const UiFonts &fonts_;
    std::optional<UiModal> modal_; // Made by Initialize; Shutdown releases it before the host's Canvas.
    PhantomCore::Visual2DNode *modeLabel_{}, *mode_{}, *minimum_{}, *maximum_{};
    std::array<PhantomCore::Visual2DNode *, SongFilterRowCount> switches_{}, labels_{};
    std::array<PhantomCore::Visual2DNode *, SongFilterRangeCount> dashes_{};
    std::array<PhantomCore::Visual2DNode *, FieldCount> fields_{};
    std::vector<std::optional<std::string>> modes_; // Dropdown order; the first, empty one is every mode.
    SongFilterDraft draft_;
    SongFilterError error_{};
    std::optional<SongFilter> applied_;
    std::uint32_t height_{720};
    bool difficultyAvailable_{};
};

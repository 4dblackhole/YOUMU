#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiFonts.h"
#include "Mode/Submodules/PlaySession.h"
#include "Texts/TextCatalog.h"
#include <array>
#include <cstdint>
#include <optional>

// A number on the play screen that is rewritten only when it changes.
struct GameplayShownNumber
{
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> node;
    std::optional<std::uint64_t> shown;
    void Set(std::uint64_t value);
};

// The combo inside the key layout (UI-02): the number, then its caption under it. The play screen and the editor's
// Preview show the same one.
class GameplayComboView final
{
  public:
    // inputPanel: the gear's input panel, whose owner removes it after Shutdown. fonts and texts are read only here.
    void Initialize(const UiFonts &fonts, PhantomCore::Visual2DNode &inputPanel, const TextCatalog &texts);
    void SetLayout(PhantomCore::Size inputPanel);
    void Update(const PlaySession &session);
    void Shutdown() noexcept;

  private:
    GameplayShownNumber combo_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> label_;
};

// Live play statistics of the redesign (UI-02): the score above the accuracy in the top-right panel (osu! layout)
// and the eight judgement counts in the bottom-right panel. Every text sits on a translucent white panel so it stays
// readable over any chart BG. Values are text in the numeric face and are rewritten only when they change.
class GameplayStatisticsView final
{
  public:
    // fonts is read only here (each text's face).
    void Initialize(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin, const UiFonts &fonts,
                    PhantomCore::Visual2DNode &root, const TextCatalog &texts);
    void SetLayout(float width);
    // Canvas bounds reserved for the accuracy text: the line below the score inside the top-right panel.
    // The width fits 100.00% so the panel never changes size during play.
    [[nodiscard]] PhantomCore::Rect AccuracyBounds() const noexcept { return accuracyBounds_; }
    void Update(const PlaySession &session);
    void Shutdown() noexcept;

  private:
    // Nodes of GameplayPresenter's Canvas, which owns them; the presenter calls Shutdown before releasing it.
    GameplayShownNumber score_;
    std::array<GameplayShownNumber, 8> counts_;
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 8> labels_{}, dots_{};
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> scorePanel_, countsPanel_;
    // The panels' images; Shutdown keeps them (see GameplayPresenter).
    PhantomCore::ImageLease scorePanelImage_, countsPanelImage_;
    PhantomCore::Rect accuracyBounds_{};
};

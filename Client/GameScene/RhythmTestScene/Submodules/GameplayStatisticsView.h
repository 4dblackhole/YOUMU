#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiFonts.h"
#include "Mode/Submodules/PlaySession.h"
#include "Texts/TextCatalog.h"
#include <array>
#include <cstdint>
#include <optional>

// Live play statistics of the redesign (UI-02): the score above the accuracy
// in the top-right panel (osu! layout), the combo inside the key layout and the eight
// judgement counts in the bottom-right panel. Every text sits on a translucent
// white panel so it stays readable over any chart BG. Values are text in the
// numeric face and are rewritten only when they change.
class GameplayStatisticsView final
{
  public:
    // fonts is read only here (each text's face).
    void Initialize(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin, const UiFonts &fonts,
                    PhantomCore::Visual2DNode &root, PhantomCore::Visual2DNode &inputPanel, const TextCatalog &texts);
    void SetLayout(float width, PhantomCore::Size inputPanel);
    // Canvas bounds reserved for the accuracy text: the line below the score inside the top-right panel.
    // The width fits 100.00% so the panel never changes size during play.
    [[nodiscard]] PhantomCore::Rect AccuracyBounds() const noexcept { return accuracyBounds_; }
    void Update(const PlaySession &session);
    void Shutdown() noexcept;

  private:
    struct Value
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> node;
        std::optional<std::uint64_t> shown;
        void Set(std::uint64_t value);
    };
    // Nodes of GameplayPresenter's Canvas, which owns them; the presenter calls Shutdown before releasing it.
    Value combo_, score_;
    std::array<Value, 8> counts_;
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 8> labels_{}, dots_{};
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> comboLabel_, scorePanel_, countsPanel_;
    // The panels' images; Shutdown keeps them (see GameplayPresenter).
    PhantomCore::ImageLease scorePanelImage_, countsPanelImage_;
    PhantomCore::Rect accuracyBounds_{};
};

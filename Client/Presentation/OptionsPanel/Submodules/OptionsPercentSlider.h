#pragma once
#include "OptionsCategory.h"

#include <optional>
#include <string>

// A 0..maximum% slider shared by the categories: the three volumes (Audio, inline rows; each up to its
// AudioVolumes::MaximumOf) and the key beam opacity and background brightness (Display, captioned rows). The engine slider
// (UiTheme::PercentSlider) takes the press and the drag; the value is saved once, when the drag is released (its
// ValueCommitted).
class OptionsPercentSlider final
{
  public:
    // Which saved value the slider shows and changes, its caption's text key and the top of its range. A slider with
    // more values than track units (music and effects) has a mark a drag lands on when it comes within one
    // track unit's worth of values, so the mark is reachable by the pointer.
    struct Binding
    {
        int (*read)(const OptionValues &){};
        void (*write)(OptionValues &, int){};
        // style-allow(raw-pointer-member): static table
        const char *textKey{};
        int maximum{MaxScreenPercent};
        std::optional<int> mark;
    };

    // A captioned row takes the next field; an inline row is placed at inlineTop (caption, track and value).
    void Create(OptionsContext &context, Binding binding, const std::string &name,
                std::optional<float> inlineTop = std::nullopt);
    void Refresh(const OptionsContext &context);
    // True while this slider holds the pointer: from a press on its track to the release that saves.
    [[nodiscard]] bool IsDragging() const;
    // Saves a released drag; false for an action of another control.
    bool ProcessAction(OptionsContext &context, const PhantomCore::Action &action);
    void Shutdown() noexcept;

  private:
    // The whole percentage a drag at value shows and saves: the mark when it is within reach, else value rounded.
    [[nodiscard]] int Landed(float value) const;

    Binding binding_{};
    // Nodes of the options panel's Canvas, which owns them; Shutdown forgets them before the Canvas goes.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> label_, slider_;
    // The theme revision the slider's style came from.
    std::uint64_t themeRevision_{};
};

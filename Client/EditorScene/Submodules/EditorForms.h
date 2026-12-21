#pragma once
#include "EditorLayout.h"
#include "EditorScene/Submodules/EditorMessage.h"
#include "Model/Submodules/EffectDocument.h"
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <variant>

// Tab bar order; EditorView keeps one IEditorTab per value.
enum class EditorTab
{
    Compose,
    Audio,
    Metadata
};
inline constexpr std::size_t EditorTabCount = 3;
// A new difficulty opens only Metadata until Create writes its files.
[[nodiscard]] constexpr bool OpensWhileCreating(EditorTab tab) noexcept
{
    return tab == EditorTab::Metadata;
}

// The right panel edits one Compose channel; the channel decides which
// document list Copy, Paste and Delete act on.
using EditorPanel = editor_layout::Channel;
enum class EditorFocus
{
    Notes,
    Timing,
    Effects
};
[[nodiscard]] constexpr EditorFocus FocusOf(EditorPanel panel) noexcept
{
    if (panel == EditorPanel::Timing)
        return EditorFocus::Timing;
    if (panel == EditorPanel::Notes)
        return EditorFocus::Notes;
    return EditorFocus::Effects;
}
// The Compose channel that draws and edits each automation type. Custom commands have none.
inline constexpr std::array<std::pair<EffectCommandType, EditorPanel>, 10> EffectChannels{{
    {EffectCommandType::ScrollSpeed, EditorPanel::ScrollSpeed},
    {EffectCommandType::NoteSpeed, EditorPanel::ScrollSpeed},
    {EffectCommandType::OverallSpeed, EditorPanel::ScrollSpeed},
    {EffectCommandType::BusVolume, EditorPanel::Volume},
    {EffectCommandType::ReverbSend, EditorPanel::AudioEffects},
    {EffectCommandType::LowPassCutoff, EditorPanel::AudioEffects},
    {EffectCommandType::HighPassCutoff, EditorPanel::AudioEffects},
    {EffectCommandType::SyncopationZone, EditorPanel::Zones},
    {EffectCommandType::Highlight, EditorPanel::Zones},
    {EffectCommandType::MeasureLineVisible, EditorPanel::Zones},
}};
[[nodiscard]] constexpr std::optional<EditorPanel> ChannelOf(EffectCommandType type) noexcept
{
    for (const auto &[listed, panel] : EffectChannels)
        if (listed == type)
            return panel;
    return std::nullopt;
}

// The Timing panel edits one directive kind at a time.
enum class EditorTimingKind
{
    Bpm,
    MeasureLength,
    Delay
};
struct EditorTimingForm
{
    EditorTimingKind kind{EditorTimingKind::Bpm};
    std::string measure{"1"}, fraction{"0/4"}, bpm{"120"}, measureLength{"4/4"}, delay{"0"};
};

// How a command is edited: a number (Value or From/To over an Area) or an On/Off state.
enum class EditorEffectValue
{
    Number,
    Toggle
};
struct EditorEffectDefinition
{
    EffectCommandType type;
    std::size_t labelIndex;
    bool hasAudioBus;
    bool area;
    EditorEffectValue value;
    // The value before the chart's first change: no effect (1x, full volume, filters open, zones off, bar lines on).
    double neutral{};
};
// Order within a channel is the order of its type buttons.
inline constexpr std::array EditorEffectDefinitions{
    EditorEffectDefinition{EffectCommandType::ScrollSpeed, 3, false, true, EditorEffectValue::Number, 1},
    EditorEffectDefinition{EffectCommandType::NoteSpeed, 2, false, true, EditorEffectValue::Number, 1},
    EditorEffectDefinition{EffectCommandType::OverallSpeed, 9, false, true, EditorEffectValue::Number, 1},
    EditorEffectDefinition{EffectCommandType::BusVolume, 0, true, true, EditorEffectValue::Number, 1},
    EditorEffectDefinition{EffectCommandType::ReverbSend, 5, true, true, EditorEffectValue::Number, 0},
    EditorEffectDefinition{EffectCommandType::LowPassCutoff, 6, true, true, EditorEffectValue::Number, 20000},
    EditorEffectDefinition{EffectCommandType::HighPassCutoff, 7, true, true, EditorEffectValue::Number, 20},
    EditorEffectDefinition{EffectCommandType::SyncopationZone, 8, false, false, EditorEffectValue::Toggle, 0},
    EditorEffectDefinition{EffectCommandType::Highlight, 4, false, false, EditorEffectValue::Toggle, 0},
    EditorEffectDefinition{EffectCommandType::MeasureLineVisible, 1, false, false, EditorEffectValue::Toggle, 1}};
[[nodiscard]] constexpr const EditorEffectDefinition *FindEffectDefinition(EffectCommandType type) noexcept
{
    for (const auto &definition : EditorEffectDefinitions)
        if (definition.type == type)
            return &definition;
    return nullptr;
}
// Syncopation Exclude presets: quarter-note divisors (1 = quarter, 2 = eighth, 4 = sixteenth ...).
inline constexpr std::array<std::size_t, 6> ExcludePresets{1, 2, 4, 3, 6, 8};

// The beat divisions a syncopation zone leaves out; none for another kind.
[[nodiscard]] inline std::span<const std::size_t> ExcludedDivisions(const EffectCommand &command) noexcept
{
    const auto *const zone = std::get_if<SyncopationZoneEffect>(&command.kind);
    return zone != nullptr ? std::span<const std::size_t>{zone->excludedDivisions} : std::span<const std::size_t>{};
}
// The same built-in curve, or the same name in [Interpolation].
[[nodiscard]] inline bool SameCurve(const CommandCurve &left, const CommandCurve &right) noexcept
{
    const auto *const named = std::get_if<NamedCurve>(&left);
    const auto *const other = std::get_if<NamedCurve>(&right);
    if (named != nullptr && other != nullptr)
        return named->name == other->name;
    const auto *const builtIn = std::get_if<AutomationCurve>(&left);
    const auto *const otherBuiltIn = std::get_if<AutomationCurve>(&right);
    return builtIn != nullptr && otherBuiltIn != nullptr && *builtIn == *otherBuiltIn;
}

struct EditorHitSoundTarget
{
    int keyType{};
};
using EditorEffectSelection = std::variant<EffectCommandType, EditorHitSoundTarget>;

// Text fields are drafts. Apply builds a candidate; document validation publishes it.
class EditorEffectForm
{
  public:
    std::string startMeasure{"1"}, startFraction{"0/4"}, endMeasure, endFraction;
    std::string beginValue{"1"}, endValue{"1"}, audioBus{"HitSound"};
    // Syncopation Exclude divisors, separated by |.
    std::string excluded;
    EditorEffectSelection selection{EffectCommandType::BusVolume};
    CommandCurve curve{AutomationCurve::Linear};
    // The row's values, or why the form cannot edit it (an effect kept but not editable); the form then keeps its own.
    [[nodiscard]] std::optional<EditorMessage> Load(const EffectDocument &, std::size_t row);
    // The effects with the form written into them, or why the typed text is refused.
    [[nodiscard]] std::variant<EffectDocument, EditorMessage> Apply(const EffectDocument &) const;

  private:
    [[nodiscard]] std::variant<EffectDocument, EditorMessage> ApplyToggle(EffectDocument, EffectCommand) const;
};

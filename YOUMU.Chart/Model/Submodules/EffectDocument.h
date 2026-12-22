#pragma once
#include "Model/Submodules/ChartTypes.h"
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

class InterpolationExpression;
enum class EffectCommandType : std::uint8_t
{
    ScrollSpeed,
    NoteSpeed,
    BusVolume,
    ReverbSend,
    LowPassCutoff,
    HighPassCutoff,
    SyncopationZone,
    Custom,
    MeasureLineVisible,
    Highlight,
    OverallSpeed,
};

// The three speed effects, the ones NSV (ignore scroll effects) leaves out.
[[nodiscard]] constexpr bool IsSpeedEffect(const EffectCommandType type) noexcept
{
    const bool lane = type == EffectCommandType::ScrollSpeed || type == EffectCommandType::NoteSpeed;
    return lane || type == EffectCommandType::OverallSpeed;
}

enum class AutomationCurve : std::uint8_t
{
    Step,
    Linear,
    Smoothstep,
    Exponential,
    Harmonic,
};

// A curve the YME defines under that name in [Interpolation].
struct NamedCurve
{
    std::string name;
    // The compiled definition; null until it is resolved. Immutable: shared by every command naming the curve and by
    // the copies of the document that editor history and CompiledEffectCommand keep.
    std::shared_ptr<const InterpolationExpression> expression;
};
using CommandCurve = std::variant<AutomationCurve, NamedCurve>;

// What a command does and the data only that kind has. The order is EffectCommandType's.
// #ScrollSpeed: the whole lane's speed (BMS); #NoteSpeed: each note's own speed (Taiko); #OverallSpeed: the spacing of
// every note on screen at once (Pump It Up).
struct ScrollSpeedEffect
{
};
struct NoteSpeedEffect
{
};
struct BusVolumeEffect
{
    std::string bus;
};
struct ReverbSendEffect
{
    std::string bus;
};
struct LowPassCutoffEffect
{
    std::string bus;
};
struct HighPassCutoffEffect
{
    std::string bus;
};
struct SyncopationZoneEffect
{
    // Beat divisions that stay out of the zone.
    std::vector<std::size_t> excludedDivisions;
};
struct CustomEffect
{
};
struct MeasureLineVisibleEffect
{
};
struct HighlightEffect
{
};
struct OverallSpeedEffect
{
};
using EffectKind =
    std::variant<ScrollSpeedEffect, NoteSpeedEffect, BusVolumeEffect, ReverbSendEffect, LowPassCutoffEffect,
                 HighPassCutoffEffect, SyncopationZoneEffect, CustomEffect, MeasureLineVisibleEffect, HighlightEffect,
                 OverallSpeedEffect>;

struct EffectCommand
{
    MusicalPosition position;
    EffectKind kind{CustomEffect{}};
    double beginValue{};
    double endValue{};
    double durationMilliseconds{};
    CommandCurve curve{AutomationCurve::Step};
    SourceLocation source;
    std::optional<MusicalPosition> endPosition;

    [[nodiscard]] EffectCommandType Type() const noexcept
    {
        return static_cast<EffectCommandType>(kind.index());
    }
};

// A kind without its data: no bus and no excluded divisions.
[[nodiscard]] EffectKind MakeEffectKind(EffectCommandType type);
// The audio bus a kind acts on; empty for a kind without one.
[[nodiscard]] std::optional<std::string_view> EffectBus(const EffectKind &kind) noexcept;
// Gives a kind with a bus that bus; another kind stays as it is.
void SetEffectBus(EffectKind &kind, std::string_view bus);
// What a command acts on: the bus for a kind with one, otherwise nothing.
[[nodiscard]] std::string_view EffectTarget(const EffectCommand &command) noexcept;

// YME uses one-based measure numbers on disk; positions remain zero-based.
struct HitSoundChange
{
    MusicalPosition position;
    std::string soundIndex;
    int keyType{};
    SourceLocation source;
};

// The YME format version the game reads and writes (FMT-01.23).
inline constexpr int YmeFormatVersion = 1;

struct EffectDocument
{
    std::filesystem::path sourcePath;
    std::map<std::string, std::filesystem::path, std::less<>> hitSounds;
    std::map<std::string, std::string, std::less<>> interpolations;
    std::vector<EffectCommand> commands;
    std::vector<HitSoundChange> hitSoundChanges;
};

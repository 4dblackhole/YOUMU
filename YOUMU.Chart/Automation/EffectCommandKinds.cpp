#include "Automation/EffectCommandKinds.h"
#include "Contract/ContractFailure.h"
#include <array>
#include <ostream>
#include <string_view>
#include <tuple>
#include <variant>

namespace
{
    [[nodiscard]] bool IsHitSoundBus(std::string_view target)
    {
        return target == "HitSound" || target == "TickSound" || target == "UserInputFeedback";
    }

    [[nodiscard]] bool IsAudioBus(std::string_view target)
    {
        return target == "Music" || IsHitSoundBus(target) || target == "UI";
    }

    // #ScrollSpeed, #NoteSpeed and #OverallSpeed name no target; the speed multiplies scrolling, so it must stay
    // positive.
    class SpeedKind final : public IEffectCommandKind
    {
      public:
        explicit constexpr SpeedKind(std::string_view name) noexcept : name_(name)
        {
        }
        [[nodiscard]] std::optional<EditError> AcceptParsedTarget(EffectCommand &,
                                                                  const std::string_view target) const override
        {
            if (!target.empty())
                return EditError{"Speed effects take no target."};
            return std::nullopt;
        }
        [[nodiscard]] std::optional<EditError> CheckValue(double value) const override
        {
            if (value <= 0)
                return EditError{"Scroll speed must be positive."};
            return std::nullopt;
        }
        void WriteCommand(std::ostream &out, const EffectCommand &) const override
        {
            out << name_;
        }

      private:
        std::string_view name_; // style-allow(reference-member): static table
    };

    // #Volume acts on the hit-sound buses only and cannot go below silence.
    class VolumeKind final : public IEffectCommandKind
    {
      public:
        [[nodiscard]] std::optional<EditError> AcceptParsedTarget(EffectCommand &command,
                                                                  const std::string_view target) const override
        {
            if (!IsHitSoundBus(target))
                return EditError{"Volume targets hit sounds: HitSound, TickSound or UserInputFeedback."};
            SetEffectBus(command.kind, target);
            return std::nullopt;
        }
        [[nodiscard]] std::optional<EditError> CheckValue(double value) const override
        {
            if (value < 0)
                return EditError{"Volume cannot be negative."};
            return std::nullopt;
        }
        [[nodiscard]] std::optional<EditError> CheckTarget(const EffectCommand &command) const override
        {
            if (!IsHitSoundBus(EffectTarget(command)))
                return EditError{"Volume targets hit sounds, not Music/UI."};
            return std::nullopt;
        }
        void WriteCommand(std::ostream &out, const EffectCommand &command) const override
        {
            out << "Volume " << EffectTarget(command);
        }
    };

    // #ReverbSend, #LowPassCutoff and #HighPassCutoff act on any audio bus.
    class AudioBusKind final : public IEffectCommandKind
    {
      public:
        explicit constexpr AudioBusKind(std::string_view name) noexcept : name_(name)
        {
        }
        [[nodiscard]] std::optional<EditError> AcceptParsedTarget(EffectCommand &command,
                                                                  const std::string_view target) const override
        {
            if (!IsAudioBus(target))
                return EditError{"Unknown audio bus."};
            SetEffectBus(command.kind, target);
            return std::nullopt;
        }
        void WriteCommand(std::ostream &out, const EffectCommand &command) const override
        {
            out << name_ << ' ' << EffectTarget(command);
        }

      private:
        std::string_view name_; // style-allow(reference-member): static table
    };

    // #Syncopation and #Highlight switch a zone ON or OFF at a point. Only an ON syncopation excludes divisors.
    class ZoneStateKind final : public IEffectCommandKind
    {
      public:
        constexpr ZoneStateKind(std::string_view name, bool excludesDivisions) noexcept
            : name_(name), excludesDivisions_(excludesDivisions)
        {
        }
        [[nodiscard]] std::optional<EditError> AcceptParsedTarget(EffectCommand &command,
                                                                  const std::string_view target) const override
        {
            if (command.endPosition || (target != "ON" && target != "OFF"))
                return EditError{"Zone state requires a point and ON/OFF."};
            command.beginValue = command.endValue = target == "ON" ? 1 : 0;
            return std::nullopt;
        }
        [[nodiscard]] bool TakesValues() const noexcept override
        {
            return false;
        }
        [[nodiscard]] bool AcceptsExclude(const EffectCommand &command) const noexcept override
        {
            return excludesDivisions_ && command.endValue == 1;
        }
        void WriteCommand(std::ostream &out, const EffectCommand &command) const override
        {
            out << name_ << (command.endValue >= .5 ? " ON" : " OFF");
        }
        void WriteStateOptions(std::ostream &out, const EffectCommand &command) const override
        {
            const auto *const zone = std::get_if<SyncopationZoneEffect>(&command.kind);
            if (zone == nullptr || zone->excludedDivisions.empty())
                return;
            out << ", Exclude=";
            for (std::size_t i = 0; i < zone->excludedDivisions.size(); ++i)
                out << (i ? "|" : "") << zone->excludedDivisions[i];
        }

      private:
        std::string_view name_; // style-allow(reference-member): static table
        bool excludesDivisions_;
    };

    // #MeasureLineVisible shows or hides the measure lines and names no target.
    class MeasureLineKind final : public IEffectCommandKind
    {
      public:
        [[nodiscard]] std::optional<EditError> AcceptParsedTarget(EffectCommand &,
                                                                  const std::string_view target) const override
        {
            if (!target.empty())
                return EditError{"MeasureLineVisible has no target."};
            return std::nullopt;
        }
        void WriteCommand(std::ostream &out, const EffectCommand &) const override
        {
            out << "MeasureLineVisible";
        }
    };

    // The default tag of an EffectCommand. No YME line selects it, so it has no rules and cannot be written.
    class CustomKind final : public IEffectCommandKind
    {
      public:
        void WriteCommand(std::ostream &, const EffectCommand &) const override
        {
            FailContract("Unsupported YME effect.");
        }
    };

    const SpeedKind scrollSpeed{"ScrollSpeed"};
    const SpeedKind noteSpeed{"NoteSpeed"};
    const VolumeKind busVolume{};
    const AudioBusKind reverbSend{"ReverbSend"};
    const AudioBusKind lowPassCutoff{"LowPassCutoff"};
    const AudioBusKind highPassCutoff{"HighPassCutoff"};
    const ZoneStateKind syncopationZone{"Syncopation", true};
    const CustomKind custom{};
    const MeasureLineKind measureLineVisible{};
    const ZoneStateKind highlight{"Highlight", false};
    const SpeedKind overallSpeed{"OverallSpeed"};

    // Indexed by EffectCommandType; the asserts keep the order tied to the enum.
    const std::array<const IEffectCommandKind *, 11> kinds{
        &scrollSpeed,    &noteSpeed,       &busVolume, &reverbSend,         &lowPassCutoff, &highPassCutoff,
        &syncopationZone, &custom,         &measureLineVisible, &highlight, &overallSpeed};
    static_assert(static_cast<std::size_t>(EffectCommandType::ScrollSpeed) == 0);
    static_assert(static_cast<std::size_t>(EffectCommandType::NoteSpeed) == 1);
    static_assert(static_cast<std::size_t>(EffectCommandType::BusVolume) == 2);
    static_assert(static_cast<std::size_t>(EffectCommandType::ReverbSend) == 3);
    static_assert(static_cast<std::size_t>(EffectCommandType::LowPassCutoff) == 4);
    static_assert(static_cast<std::size_t>(EffectCommandType::HighPassCutoff) == 5);
    static_assert(static_cast<std::size_t>(EffectCommandType::SyncopationZone) == 6);
    static_assert(static_cast<std::size_t>(EffectCommandType::Custom) == 7);
    static_assert(static_cast<std::size_t>(EffectCommandType::MeasureLineVisible) == 8);
    static_assert(static_cast<std::size_t>(EffectCommandType::Highlight) == 9);
    static_assert(static_cast<std::size_t>(EffectCommandType::OverallSpeed) == 10);
} // namespace

const IEffectCommandKind &EffectCommandKindFor(EffectCommandType type) noexcept
{
    const auto index = static_cast<std::size_t>(type);
    return index < kinds.size() ? *kinds[index] : custom;
}

EffectKind MakeEffectKind(const EffectCommandType type)
{
    // In EffectCommandType's order; a tag outside the enum is Custom.
    static const std::array<EffectKind, std::variant_size_v<EffectKind>> made{
        ScrollSpeedEffect{},    NoteSpeedEffect{},       BusVolumeEffect{}, ReverbSendEffect{},        LowPassCutoffEffect{},
        HighPassCutoffEffect{}, SyncopationZoneEffect{}, CustomEffect{},    MeasureLineVisibleEffect{}, HighlightEffect{},
        OverallSpeedEffect{}};
    static_assert(std::variant_size_v<EffectKind> == std::tuple_size_v<decltype(kinds)>);
    const auto index = static_cast<std::size_t>(type);
    return index < made.size() ? made[index] : EffectKind{CustomEffect{}};
}

std::optional<std::string_view> EffectBus(const EffectKind &kind) noexcept
{
    return std::visit(
        [](const auto &effect) -> std::optional<std::string_view> {
            if constexpr (requires { effect.bus; })
                return effect.bus;
            else
                return std::nullopt;
        },
        kind);
}

void SetEffectBus(EffectKind &kind, const std::string_view bus)
{
    std::visit(
        [bus](auto &effect) {
            if constexpr (requires { effect.bus; })
                effect.bus = bus;
        },
        kind);
}

std::string_view EffectTarget(const EffectCommand &command) noexcept
{
    return EffectBus(command.kind).value_or(std::string_view{});
}

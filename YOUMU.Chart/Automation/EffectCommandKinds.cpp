#include "Automation/EffectCommandKinds.h"
#include <array>
#include <ostream>
#include <stdexcept>
#include <string_view>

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

    // #ScrollSpeed Whole or Separate; the speed multiplies scrolling, so it must stay positive.
    class ScrollSpeedKind final : public IEffectCommandKind
    {
      public:
        explicit constexpr ScrollSpeedKind(std::string_view target) noexcept : target_(target)
        {
        }
        [[nodiscard]] std::optional<EditError> CheckValue(double value) const override
        {
            if (value <= 0)
                return EditError{"Scroll speed must be positive."};
            return std::nullopt;
        }
        void WriteCommand(std::ostream &out, const EffectCommand &) const override
        {
            out << "ScrollSpeed " << target_;
        }

      private:
        std::string_view target_;
    };

    // #Volume acts on the hit-sound buses only and cannot go below silence.
    class VolumeKind final : public IEffectCommandKind
    {
      public:
        void AcceptParsedTarget(EffectCommand &command) const override
        {
            if (!IsHitSoundBus(command.target))
                throw std::invalid_argument("Volume targets hit sounds: HitSound, "
                                            "TickSound or UserInputFeedback.");
        }
        [[nodiscard]] std::optional<EditError> CheckValue(double value) const override
        {
            if (value < 0)
                return EditError{"Volume cannot be negative."};
            return std::nullopt;
        }
        [[nodiscard]] std::optional<EditError> CheckTarget(const EffectCommand &command) const override
        {
            if (!IsHitSoundBus(command.target))
                return EditError{"Volume targets hit sounds, not Music/UI."};
            return std::nullopt;
        }
        void WriteCommand(std::ostream &out, const EffectCommand &command) const override
        {
            out << "Volume " << command.target;
        }
    };

    // #ReverbSend, #LowPassCutoff and #HighPassCutoff act on any audio bus.
    class AudioBusKind final : public IEffectCommandKind
    {
      public:
        explicit constexpr AudioBusKind(std::string_view name) noexcept : name_(name)
        {
        }
        void AcceptParsedTarget(EffectCommand &command) const override
        {
            if (!IsAudioBus(command.target))
                throw std::invalid_argument("Unknown audio bus.");
        }
        void WriteCommand(std::ostream &out, const EffectCommand &command) const override
        {
            out << name_ << ' ' << command.target;
        }

      private:
        std::string_view name_;
    };

    // #Syncopation and #Highlight switch a zone ON or OFF at a point. Only an ON syncopation excludes divisors.
    class ZoneStateKind final : public IEffectCommandKind
    {
      public:
        constexpr ZoneStateKind(std::string_view name, bool excludesDivisions) noexcept
            : name_(name), excludesDivisions_(excludesDivisions)
        {
        }
        void AcceptParsedTarget(EffectCommand &command) const override
        {
            if (command.endPosition || (command.target != "ON" && command.target != "OFF"))
                throw std::invalid_argument("Zone state requires a point and ON/OFF.");
            command.beginValue = command.endValue = command.target == "ON" ? 1 : 0;
            command.target.clear();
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
            if (command.excludedDivisions.empty())
                return;
            out << ", Exclude=";
            for (std::size_t i = 0; i < command.excludedDivisions.size(); ++i)
                out << (i ? "|" : "") << command.excludedDivisions[i];
        }

      private:
        std::string_view name_;
        bool excludesDivisions_;
    };

    // #MeasureLineVisible shows or hides the measure lines and names no target.
    class MeasureLineKind final : public IEffectCommandKind
    {
      public:
        void AcceptParsedTarget(EffectCommand &command) const override
        {
            if (!command.target.empty())
                throw std::invalid_argument("MeasureLineVisible has no target.");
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
            throw std::invalid_argument("Unsupported YME effect.");
        }
    };

    const ScrollSpeedKind scrollSpeed{"Whole"};
    const ScrollSpeedKind noteSpeed{"Separate"};
    const VolumeKind busVolume{};
    const AudioBusKind reverbSend{"ReverbSend"};
    const AudioBusKind lowPassCutoff{"LowPassCutoff"};
    const AudioBusKind highPassCutoff{"HighPassCutoff"};
    const ZoneStateKind syncopationZone{"Syncopation", true};
    const CustomKind custom{};
    const MeasureLineKind measureLineVisible{};
    const ZoneStateKind highlight{"Highlight", false};

    // Indexed by EffectCommandType; the asserts keep the order tied to the enum.
    const std::array<const IEffectCommandKind *, 10> kinds{
        &scrollSpeed,    &noteSpeed,       &busVolume, &reverbSend,         &lowPassCutoff,
        &highPassCutoff, &syncopationZone, &custom,    &measureLineVisible, &highlight};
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
} // namespace

const IEffectCommandKind &EffectCommandKindFor(EffectCommandType type) noexcept
{
    const auto index = static_cast<std::size_t>(type);
    return index < kinds.size() ? *kinds[index] : custom;
}

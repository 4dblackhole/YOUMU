#include "EditorTimingKinds.h"
#include "EditorValueParsing.h"
#include "EditorWorkspace.h"
#include <array>
#include <format>
#include <stdexcept>

namespace
{
    class BpmKind final : public EditorTimingKindRules
    {
      public:
        std::string &Value(EditorTimingForm &form) const noexcept override { return form.bpm; }
        std::wstring_view ValueCaption(const TextCatalog &texts, const EditorTextSet &) const override
        {
            return texts.Get("Editor.bpm");
        }
        void Load(EditorTimingForm &form, const TimingDirective &directive) const override
        {
            form.bpm = std::format("{:g}", directive.value);
        }
        void Add(EditorWorkspace &workspace) const override { workspace.ApplyBpm(); }
        std::optional<TimingDirective> Directive(const EditorTimingForm &form) const override
        {
            const auto position = Position(form.measure, form.fraction);
            const auto bpm = Number(form.bpm);
            if (bpm <= 0)
                throw std::invalid_argument("BPM must be positive.");
            return TimingDirective{position, TimingDirectiveType::Bpm, bpm};
        }
    };

    class MeasureLengthKind final : public EditorTimingKindRules
    {
      public:
        std::string &Value(EditorTimingForm &form) const noexcept override { return form.measureLength; }
        std::wstring_view ValueCaption(const TextCatalog &, const EditorTextSet &text) const override
        {
            return text.measureLength;
        }
        bool HasBeat() const noexcept override { return false; }
        void Load(EditorTimingForm &form, const TimingDirective &directive) const override
        {
            form.measureLength = MeasureLengthText(directive.ratio);
        }
        void Add(EditorWorkspace &workspace) const override { workspace.ApplyMeasureLength(); }
        std::optional<TimingDirective> Directive(const EditorTimingForm &) const override { return std::nullopt; }
    };

    class DelayKind final : public EditorTimingKindRules
    {
      public:
        std::string &Value(EditorTimingForm &form) const noexcept override { return form.delay; }
        std::wstring_view ValueCaption(const TextCatalog &texts, const EditorTextSet &) const override
        {
            return texts.Get("Editor.delayMilliseconds");
        }
        bool Cuts(const EditorTimingForm &form) const noexcept override
        {
            return !form.delay.empty() && form.delay.front() == '-';
        }
        void Load(EditorTimingForm &form, const TimingDirective &directive) const override
        {
            form.delay = std::format("{:g}", directive.value);
        }
        void Add(EditorWorkspace &workspace) const override { workspace.ApplyDelay(); }
        std::optional<TimingDirective> Directive(const EditorTimingForm &form) const override
        {
            const auto position = Position(form.measure, form.fraction);
            return TimingDirective{position, TimingDirectiveType::DelayMilliseconds, Number(form.delay)};
        }
    };

    // Stateless: one shared, immutable instance per kind, in EditorTimingKind order.
    const BpmKind bpmKind{};
    const MeasureLengthKind measureLengthKind{};
    const DelayKind delayKind{};
    const std::array<const EditorTimingKindRules *, 3> kinds{&bpmKind, &measureLengthKind, &delayKind};
} // namespace

const EditorTimingKindRules &TimingKind(EditorTimingKind kind) noexcept
{
    return *kinds[static_cast<std::size_t>(kind)];
}

EditorTimingKind TimingKindOf(TimingDirectiveType type) noexcept
{
    if (type == TimingDirectiveType::Bpm)
        return EditorTimingKind::Bpm;
    if (type == TimingDirectiveType::MeasureLength)
        return EditorTimingKind::MeasureLength;
    return EditorTimingKind::Delay;
}

#include "EditorTimingKinds.h"
#include "EditorValueParsing.h"
#include "EditorWorkspace.h"
#include <array>
#include <format>

namespace
{
    // The shortest text that reads back as the same number, so Apply without a change writes the same value.
    [[nodiscard]] std::string ExactNumber(const double value)
    {
        return std::format("{}", value);
    }

    // A kind whose change is one directive at a beat: Add writes it, Apply writes it over the selected row.
    class PointKind : public EditorTimingKindRules
    {
      public:
        std::optional<EditorMessage> Add(EditorWorkspace &workspace) const override
        {
            return Write(workspace, std::nullopt);
        }
        std::optional<EditorMessage> ReplaceRow(EditorWorkspace &workspace, std::size_t row) const override
        {
            return Write(workspace, row);
        }

      private:
        // The directive the form writes, or why the typed text is refused.
        [[nodiscard]] virtual Parsed<TimingDirective> Directive(const EditorTimingForm &form) const = 0;
        std::optional<EditorMessage> Write(EditorWorkspace &workspace, std::optional<std::size_t> row) const
        {
            const auto directive = Directive(workspace.TimingForm());
            if (const auto *refused = std::get_if<EditorMessage>(&directive))
                return *refused;
            return workspace.WriteTiming(std::get<TimingDirective>(directive), row);
        }
    };

    class BpmKind final : public PointKind
    {
      public:
        std::string EditorTimingForm::*ValueField() const noexcept override { return &EditorTimingForm::bpm; }
        std::wstring_view ValueCaption(const TextCatalog &texts, const EditorTextSet &) const override
        {
            return texts.Get("Editor.bpm");
        }
        void Load(EditorTimingForm &form, const TimingDirective &directive) const override
        {
            form.bpm = ExactNumber(directive.value);
        }

      private:
        Parsed<TimingDirective> Directive(const EditorTimingForm &form) const override
        {
            const auto position = ParsePosition(form.measure, form.fraction);
            if (const auto *refused = std::get_if<EditorMessage>(&position))
                return *refused;
            const auto bpm = ParseNumber(form.bpm);
            if (const auto *refused = std::get_if<EditorMessage>(&bpm))
                return *refused;
            if (std::get<double>(bpm) <= 0)
                return EditorMessage::Keyed("Editor.errors.bpmPositive");
            return TimingDirective{std::get<MusicalPosition>(position), TimingDirectiveType::Bpm, std::get<double>(bpm)};
        }
    };

    // A measure length moves the notes after it, so it keeps the document's carry rules instead of one write.
    class MeasureLengthKind final : public EditorTimingKindRules
    {
      public:
        std::string EditorTimingForm::*ValueField() const noexcept override { return &EditorTimingForm::measureLength; }
        std::wstring_view ValueCaption(const TextCatalog &, const EditorTextSet &text) const override
        {
            return text.measureLength;
        }
        bool HasBeat() const noexcept override { return false; }
        void Load(EditorTimingForm &form, const TimingDirective &directive) const override
        {
            form.measureLength = MeasureLengthText(directive.ratio);
        }
        std::optional<EditorMessage> Add(EditorWorkspace &workspace) const override
        {
            return workspace.ApplyMeasureLength();
        }
        // The row goes in the same edit, so a refused length leaves it.
        std::optional<EditorMessage> ReplaceRow(EditorWorkspace &workspace, std::size_t row) const override
        {
            return workspace.ApplyMeasureLength(row);
        }
    };

    class DelayKind final : public PointKind
    {
      public:
        std::string EditorTimingForm::*ValueField() const noexcept override { return &EditorTimingForm::delay; }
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
            form.delay = ExactNumber(directive.value);
        }

      private:
        Parsed<TimingDirective> Directive(const EditorTimingForm &form) const override
        {
            const auto position = ParsePosition(form.measure, form.fraction);
            if (const auto *refused = std::get_if<EditorMessage>(&position))
                return *refused;
            const auto delay = ParseNumber(form.delay);
            if (const auto *refused = std::get_if<EditorMessage>(&delay))
                return *refused;
            return TimingDirective{std::get<MusicalPosition>(position), TimingDirectiveType::DelayMilliseconds,
                                   std::get<double>(delay)};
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

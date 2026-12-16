#pragma once
#include "EditorForms.h"
#include "EditorScene/Submodules/EditorMessage.h"
#include "Model/Submodules/PatternDocument.h"
#include "Texts/EditorScene/EditorTexts.h"
#include "Texts/TextCatalog.h"
#include <optional>
#include <string>
#include <string_view>

class EditorWorkspace;

// One directive kind of the Timing panel (EditorTimingKind): the form's value field, how a list row loads into
// the form, and how Add and Apply write it. The kinds hold no state; TimingKind hands out the one per value.
class EditorTimingKindRules
{
  public:
    virtual ~EditorTimingKindRules() = default;
    // The form's field this kind's value is typed into.
    [[nodiscard]] virtual std::string EditorTimingForm::*ValueField() const noexcept = 0;
    [[nodiscard]] virtual std::wstring_view ValueCaption(const TextCatalog &texts, const EditorTextSet &text) const = 0;
    // Whether the change sits at a beat inside its measure; a measure length starts its measure.
    [[nodiscard]] virtual bool HasBeat() const noexcept { return true; }
    // Whether the typed value removes a section before the change (a negative delay).
    [[nodiscard]] virtual bool Cuts(const EditorTimingForm &) const noexcept { return false; }
    // The form for a directive of this kind.
    virtual void Load(EditorTimingForm &form, const TimingDirective &directive) const = 0;
    // Add: the workspace's form written at its position. Both return why the form or the document refused it.
    [[nodiscard]] virtual std::optional<EditorMessage> Add(EditorWorkspace &workspace) const = 0;
    // Apply: the form replaces timing row `row`, which EditorWorkspace::ApplyTimingRow checked exists.
    [[nodiscard]] virtual std::optional<EditorMessage> ReplaceRow(EditorWorkspace &workspace,
                                                                  std::size_t row) const = 0;
};

[[nodiscard]] const EditorTimingKindRules &TimingKind(EditorTimingKind kind) noexcept;
// The kind a directive of `type` edits as.
[[nodiscard]] EditorTimingKind TimingKindOf(TimingDirectiveType type) noexcept;

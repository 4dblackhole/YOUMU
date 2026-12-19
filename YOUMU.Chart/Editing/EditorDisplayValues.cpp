#include "Editing/EditorDisplayValues.h"
#include "Automation/InterpolationExpression.h"

double EditorDisplayValues::EffectValueAt(const IEditorDocument &document, const EffectCommandType type,
                                          const MusicalPosition position, const double fallback)
{
    Follow(document);
    const EffectCommand *command = document.ActiveEffect(type, position);
    return command != nullptr ? fallback_.Resolve(*command, document.Timeline().TryEffectValueAt(*command, position))
                              : fallback;
}

double EditorDisplayValues::CurveValueAt(const IEditorDocument &document, const EffectCommand &command,
                                         const double progress)
{
    Follow(document);
    return fallback_.Resolve(command, TryEvaluateInterpolation(command, progress));
}

std::string_view EditorDisplayValues::Error(const IEditorDocument &document) const noexcept
{
    return revision_ == document.Revision() ? fallback_.Error() : std::string_view{};
}

void EditorDisplayValues::Follow(const IEditorDocument &document)
{
    if (revision_ == document.Revision())
        return;
    fallback_.Clear();
    revision_ = document.Revision();
}

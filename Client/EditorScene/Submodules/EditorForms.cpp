#include "EditorForms.h"
#include "EditorValueParsing.h"
#include <algorithm>

void EditorEffectForm::Load(const EffectDocument &effects, std::size_t row)
{
    auto draft = *this;
    draft.endMeasure.clear();
    draft.endFraction.clear();
    if (row < effects.commands.size())
    {
        const auto &command = effects.commands[row];
        const auto *definition = FindEffectDefinition(command.type);
        if (!definition)
            throw std::runtime_error("This effect is preserved; its editor is not supported.");
        draft.selection = command.type;
        draft.startMeasure = std::to_string(command.position.measure + 1);
        draft.startFraction = Fraction(command.position.fraction);
        draft.beginValue = std::to_string(command.beginValue);
        draft.endValue = std::to_string(command.endValue);
        if (definition->value == EditorEffectValue::Toggle)
            draft.beginValue = draft.endValue = command.endValue >= .5 ? "1" : "0";
        if (definition->hasAudioBus)
            draft.audioBus = command.target;
        draft.curve = command.curve;
        draft.curveName = command.curveName;
        draft.excluded.clear();
        for (const auto division : command.excludedDivisions)
            draft.excluded += (draft.excluded.empty() ? "" : "|") + std::to_string(division);
        if (command.endPosition)
        {
            draft.endMeasure = std::to_string(command.endPosition->measure + 1);
            draft.endFraction = Fraction(command.endPosition->fraction);
        }
    }
    else
    {
        const auto &change = effects.hitSoundChanges.at(row - effects.commands.size());
        draft.selection = EditorHitSoundTarget{change.keyType};
        draft.startMeasure = std::to_string(change.position.measure + 1);
        draft.startFraction = Fraction(change.position.fraction);
        draft.beginValue = change.soundIndex;
    }
    *this = std::move(draft);
}
std::variant<EffectDocument, EditError> EditorEffectForm::Apply(const EffectDocument &source) const
{
    auto effects = source;
    const auto start = ParsePosition(startMeasure, startFraction);
    if (const auto *refused = std::get_if<std::string>(&start))
        return EditError{*refused};
    const auto &position = std::get<MusicalPosition>(start);
    if (const auto *sound = std::get_if<EditorHitSoundTarget>(&selection))
    {
        std::erase_if(effects.hitSoundChanges,
                      [&](const auto &c) { return c.position == position && c.keyType == sound->keyType; });
        effects.hitSoundChanges.push_back({position, beginValue, sound->keyType});
        return effects;
    }
    EffectCommand command;
    command.position = position;
    command.type = std::get<EffectCommandType>(selection);
    const auto *definition = FindEffectDefinition(command.type);
    if (!definition)
        return EditError{"Unsupported automation type."};
    command.target = definition->hasAudioBus ? audioBus : "";
    if (definition->value == EditorEffectValue::Toggle)
        return ApplyToggle(std::move(effects), std::move(command));
    const auto begin = ParseNumber(beginValue);
    if (const auto *refused = std::get_if<std::string>(&begin))
        return EditError{*refused};
    const auto end = ParseNumber(endValue);
    if (const auto *refused = std::get_if<std::string>(&end))
        return EditError{*refused};
    command.beginValue = std::get<double>(begin);
    command.endValue = std::get<double>(end);
    command.curve = curve;
    command.curveName = curveName;
    if (command.curve == AutomationCurve::Expression)
    {
        const auto current = std::ranges::find_if(source.commands, [&](const auto &c) { return c.curveName == curveName; });
        if (current != source.commands.end()) command.interpolation = current->interpolation;
    }
    if (!endMeasure.empty() || !endFraction.empty())
    {
        const auto finish = ParsePosition(endMeasure, endFraction);
        if (const auto *refused = std::get_if<std::string>(&finish))
            return EditError{*refused};
        command.endPosition = std::get<MusicalPosition>(finish);
    }
    else
        command.endValue = command.beginValue;
    std::erase_if(effects.commands, [&](const auto &c) {
        return c.position == position && c.type == command.type && c.target == command.target;
    });
    effects.commands.push_back(std::move(command));
    return effects;
}

std::variant<EffectDocument, EditError> EditorEffectForm::ApplyToggle(EffectDocument effects,
                                                                      EffectCommand command) const
{
    // On/Off states are points; Syncopation On may exclude notes on given grids.
    const auto state = ParseNumber(beginValue);
    if (const auto *refused = std::get_if<std::string>(&state))
        return EditError{*refused};
    const bool on = std::get<double>(state) >= .5;
    command.beginValue = command.endValue = on ? 1 : 0;
    command.curve = AutomationCurve::Step;
    if (command.type == EffectCommandType::SyncopationZone && on && !excluded.empty())
    {
        std::size_t start = 0;
        while (start <= excluded.size())
        {
            const auto end = std::min(excluded.find('|', start), excluded.size());
            const auto division = ParseInteger(excluded.substr(start, end - start));
            if (const auto *refused = std::get_if<std::string>(&division))
                return EditError{*refused};
            const auto divisor = std::get<std::int64_t>(division);
            if (divisor < 1 || divisor > 1024)
                return EditError{"Exclude requires beat divisors 1..1024 separated by |."};
            command.excludedDivisions.push_back(static_cast<std::size_t>(divisor));
            start = end + 1;
        }
    }
    std::erase_if(effects.commands,
                  [&](const auto &c) { return c.position == command.position && c.type == command.type; });
    effects.commands.push_back(std::move(command));
    return effects;
}

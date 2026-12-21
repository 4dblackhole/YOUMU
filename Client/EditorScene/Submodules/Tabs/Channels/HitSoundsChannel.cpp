#include "HitSoundsChannel.h"
#include "../../EditorChangeMarks.h"
#include "Utf8/Utf8.h"
#include <algorithm>
using namespace PhantomCore;

using namespace editor_ui;

std::wstring HitSoundsChannel::HeadValue(MusicalPosition cursor, std::size_t) const
{
    std::wstring text;
    for (const auto &choice : state_->Mode().SoundChoices(*texts_))
    {
        std::string sound = "Def";
        std::optional<MusicalPosition> latest;
        for (const auto &change : state_->Document().Effects().hitSoundChanges)
        {
            const bool applies = change.keyType == choice.keyType && change.position <= cursor;
            if (applies && (!latest || *latest <= change.position))
            {
                latest = change.position;
                sound = change.soundIndex;
            }
        }
        text += (text.empty() ? L"" : L" · ") + utf8::ToWideLossy(sound);
    }
    return text;
}

void HitSoundsChannel::DrawGraph(const ComposeGraph &graph)
{
    // Don changes above, Kat changes below. A chip reaches this far past the graph's edges.
    constexpr float ChipReach = 90;
    const float top = graph.area.y, h = graph.area.height;
    const auto &document = state_->Document();
    const auto &timeline = document.Timeline();
    const auto &effects = document.Effects();
    const auto choices = state_->Mode().SoundChoices(*texts_);
    // Only the changes in the graph's time span (Entries are compiled once per edit and sorted by time).
    const auto &entries = Entries();
    const auto shown =
        std::ranges::lower_bound(entries, graph.axis.TimeAt(graph.Left() - ChipReach), {}, &ListEntry::time);
    for (auto entry = shown; entry != entries.end(); ++entry)
    {
        const float x = graph.axis.X(entry->time);
        if (x > graph.Right() + ChipReach)
            break;
        const std::size_t i = entry->row - effects.commands.size();
        const auto &change = effects.hitSoundChanges[i];
        if (!timeline.IsPositionActive(change.position) || !graph.Visible(x, ChipReach))
            continue;
        const auto choice = std::ranges::find(choices, change.keyType, &EditorSoundChoice::keyType);
        const bool first = choice == choices.begin();
        const auto color = HitSoundColor(change.keyType, choices, view_.Theme().Compose());
        Box({x - 1, top + 3, 2, h - 6}, color);
        const auto name = choice == choices.end() ? std::to_wstring(change.keyType) : choice->label;
        Chip(x, top + h * (first ? .3F : .72F), name + L" " + utf8::ToWideLossy(change.soundIndex), color,
             SelectedRow(effects.commands.size() + i), 16, effects.commands.size() + i);
    }
}

std::vector<EditorEffectSelection> HitSoundsChannel::Kinds() const
{
    std::vector<EditorEffectSelection> kinds;
    for (const auto &choice : state_->Mode().SoundChoices(*texts_))
        kinds.emplace_back(EditorHitSoundTarget{choice.keyType});
    return kinds;
}

bool HitSoundsChannel::Holds(const EditorEffectSelection &selection) const
{
    return std::holds_alternative<EditorHitSoundTarget>(selection);
}

bool HitSoundsChannel::Lists(std::size_t row) const
{
    // Commands never belong here (ChannelOf has no hit sound type); the sound changes follow them.
    const auto &effects = state_->Document().Effects();
    return row >= effects.commands.size() && row - effects.commands.size() < effects.hitSoundChanges.size();
}

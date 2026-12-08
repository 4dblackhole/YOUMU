#include "HitSoundsChannel.h"
#include <algorithm>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;

std::wstring HitSoundsChannel::HeadValue(MusicalPosition cursor) const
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
        text += (text.empty() ? L"" : L" · ") + Wide(sound);
    }
    return text;
}

void HitSoundsChannel::DrawLane(const ComposeLane &lane)
{
    // Don changes above, Kat changes below.
    constexpr float top = layout::ChannelTop(layout::Channel::HitSounds), h = layout::ChannelHeight(layout::Channel::HitSounds);
    const auto &document = state_->Document();
    const auto &timeline = document.Timeline();
    const auto &effects = document.Effects();
    const auto choices = state_->Mode().SoundChoices(*texts_);
    for (std::size_t i = 0; i < effects.hitSoundChanges.size(); ++i)
    {
        const auto &change = effects.hitSoundChanges[i];
        if (!timeline.IsPositionActive(change.position))
            continue;
        const float x = lane.axis.X(timeline.Compile(change.position));
        if (!lane.Visible(x, 90))
            continue;
        const auto choice = std::ranges::find(choices, change.keyType, &EditorSoundChoice::keyType);
        const bool first = choice == choices.begin();
        const auto color = first ? ui_colors::Rgb(0xE0353F) : ui_colors::Rgb(0x2380DA);
        Box({x - 1, top + 3, 2, h - 6}, color);
        const auto name = choice == choices.end() ? std::to_wstring(change.keyType) : choice->label;
        Chip(x, top + h * (first ? .3F : .72F), name + L" " + Wide(change.soundIndex), color,
             SelectedRow(effects.commands.size() + i), 16);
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

#include "BuzzNoteLook.h"

const NoteSprite &BuzzNoteLook::Head(const NoteArt &art) const noexcept
{
    return art.note.head;
}

void BuzzNoteLook::CreateParts(NoteVisualLayers &layers, const NoteLookContext &context) const
{
    const auto &art = context.art;
    if (context.hasEndTime)
        CreateLongNoteParts(layers, art.parts, art.buzzTick, context.ambientColor);
    CreateTintedHead(layers, art.note, context.ambientColor);
}

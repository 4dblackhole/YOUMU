#include "RollNoteLook.h"

const NoteSprite &RollNoteLook::Head(const NoteArt &art) const noexcept
{
    return (art.*head_).head;
}

void RollNoteLook::CreateParts(NoteVisualLayers &layers, const NoteLookContext &context) const
{
    const auto &art = context.art;
    if (context.hasEndTime)
        CreateLongNoteParts(layers, art.*parts_, art.tick, context.ambientColor);
    CreateTintedHead(layers, art.*head_, context.ambientColor);
    if (context.hasProgress)
        CreateHitCounter(layers, *context.hudRoot, art.counter, *context.fonts, context.id);
}

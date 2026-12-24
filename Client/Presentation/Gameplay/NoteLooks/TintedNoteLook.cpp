#include "TintedNoteLook.h"

const NoteSprite &TintedNoteLook::Head(const NoteArt &art) const noexcept
{
    return (art.*head_).head;
}

void TintedNoteLook::CreateParts(NoteVisualLayers &layers, const NoteLookContext &context) const
{
    CreateTintedHead(layers, context.art.*head_, context.ambientColor);
}

void TintedNoteLook::ShowHead(NoteVisualLayers &layers, const NoteArt &art, const PhantomCore::Color ambientColor) const
{
    ShowTintedHead(layers, art.*head_, ambientColor);
}

#include "BalloonNoteLook.h"

namespace
{
    // A balloon grows from 72% to 110% while it is hit and pops to 140% while fading.
    constexpr float BalloonStartScale = 0.72F, BalloonEndScale = 1.10F, BalloonPopScale = 1.40F;
    // A balloon does not turn.
    constexpr float BalloonTurns = 0.0F;
}

const NoteSprite &BalloonNoteLook::Head(const NoteArt &art) const noexcept
{
    return art.balloon.head;
}

void BalloonNoteLook::CreateParts(NoteVisualLayers &layers, const NoteLookContext &context) const
{
    const auto &art = context.art;
    CreateUprightHead(layers, art.balloon.head);
    CreateFocusProcessing(layers, *context.hudRoot, art.balloon.processing, context.id);
    CreateHitCounter(layers, *context.hudRoot, art.counter, *context.fonts, context.id);
}

float BalloonNoteLook::HitScale(const float completion) const noexcept
{
    return BalloonStartScale + completion * (BalloonEndScale - BalloonStartScale);
}

float BalloonNoteLook::FinishScale(const float progress) const noexcept
{
    return BalloonEndScale + progress * (BalloonPopScale - BalloonEndScale);
}

float BalloonNoteLook::Turns(RhythmTime) const noexcept
{
    return BalloonTurns;
}

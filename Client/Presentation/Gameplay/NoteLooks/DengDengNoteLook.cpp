#include "DengDengNoteLook.h"

namespace
{
    // DengDeng turns once every 0.6 s.
    constexpr float DengDengTurnMicroseconds = 600'000.0F;
    // DengDeng keeps its art's own size while it is hit and while it fades.
    constexpr float DengDengScale = 1.0F;
}

const NoteSprite &DengDengNoteLook::Head(const NoteArt &art) const noexcept
{
    return art.dengDeng.head;
}

void DengDengNoteLook::CreateParts(NoteVisualLayers &layers, const NoteLookContext &context) const
{
    const auto &art = context.art;
    CreateUprightHead(layers, art.dengDeng.head);
    CreateFocusProcessing(layers, *context.hudRoot, art.dengDeng.processing, context.id);
    CreateHitCounter(layers, *context.hudRoot, art.counter, *context.fonts, context.id);
}

float DengDengNoteLook::HitScale(float) const noexcept
{
    return DengDengScale;
}

float DengDengNoteLook::FinishScale(float) const noexcept
{
    return DengDengScale;
}

float DengDengNoteLook::Turns(const RhythmTime time) const noexcept
{
    return static_cast<float>(time.count()) / DengDengTurnMicroseconds;
}

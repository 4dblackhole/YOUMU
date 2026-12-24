#include "NoteParts.h"
#include "../GameplaySupport.h"
#include "Presentation/UiColors.h"

#include <format>

using namespace PhantomCore;

namespace
{
    // Balloon/DengDeng art is upright: the plate's centre is the note position and the knot or the
    // handle hangs below it. The plate is the art's top square, so its centre is half the width
    // below the top edge.
    [[nodiscard]] Point PlatePivot(const Size art) noexcept
    {
        return {0.5F, 1.0F - art.width * 0.5F / art.height};
    }
    // Draw order inside a note's root: the long-note body and tail behind the head, each under its untinted
    // overlay. The tail's overlay and the head share a Z, so the head, created later, draws above it.
    constexpr int BodyZ = 0, BodyOverlayZ = 1, TailZ = 2, TailOverlayZ = 3, HeadZ = 3, HeadOverlayZ = 4;
    // HUD-level art above the lane: a focus note's processing art under the remaining-hit badge.
    constexpr int ProcessingZ = 7, CounterZ = 8;
    // The body starts one pixel long; GameplayNoteView stretches it to the tail every frame.
    constexpr float InitialBodyLength = 1.0F;
    constexpr int CounterFontWeight = 800;
}

void CreateLongNoteParts(NoteVisualLayers &layers, const LongPartArt &parts, const NoteSprite &tick,
                         const Color ambientColor)
{
    // Body and tail are Ambient-colored and sit behind the circular
    // head. The white head overlay is a separate untinted draw packet.
    const auto &body = parts.body;
    const auto bodyOverlay = parts.bodyOverlay;
    const auto &tail = parts.tail;
    const auto tailOverlay = parts.tailOverlay;
    const float diameter = layers.diameter;
    layers.bodyWidth = body.size.width;
    layers.tailWidth = tail.size.width;
    layers.tailHeight = tail.size.height;
    const float bodyX = (diameter - layers.bodyWidth) * 0.5F;
    const float tailX = (diameter - layers.tailWidth) * 0.5F;
    layers.body = CreateSprite(*layers.root, {bodyX, diameter * 0.5F, layers.bodyWidth, InitialBodyLength},
                                body.image, "AmbientBody");
    RequireComponent<SpriteVisualComponent>(*layers.body).SetTint(ambientColor);
    layers.body->SetZIndex(BodyZ);
    layers.bodyOverlay = CreateSprite(*layers.root, {bodyX, diameter * 0.5F, layers.bodyWidth, InitialBodyLength},
                                       bodyOverlay, "BodyOverlay");
    layers.bodyOverlay->SetZIndex(BodyOverlayZ);
    layers.tail = CreateSprite(*layers.root, {tailX, 0.0F, layers.tailWidth, layers.tailHeight},
                                tail.image, "AmbientTail");
    RequireComponent<SpriteVisualComponent>(*layers.tail).SetTint(ambientColor);
    layers.tail->SetZIndex(TailZ);
    layers.tail->SetPivot({0.5F, 0.5F});
    layers.tail->SetPosition({tailX + layers.tailWidth * 0.5F, layers.tailHeight * 0.5F});
    layers.tailOverlay = CreateSprite(*layers.root, {tailX, 0.0F, layers.tailWidth, layers.tailHeight},
                                       tailOverlay, "TailOverlay");
    layers.tailOverlay->SetZIndex(TailOverlayZ);
    layers.tailOverlay->SetPivot({0.5F, 0.5F});
    layers.tailOverlay->SetPosition({tailX + layers.tailWidth * 0.5F, layers.tailHeight * 0.5F});

    layers.tickImage = tick.image;
    layers.tickSize = tick.size;
}

void CreateTintedHead(NoteVisualLayers &layers, const TintedHeadArt &art, const Color ambientColor)
{
    layers.ambient = CreateSprite(*layers.root, {}, art.head.image, "AmbientHead");
    layers.ambient->SetZIndex(HeadZ);
    layers.overlay = CreateSprite(*layers.root, {}, art.overlay, "UntintedOverlay");
    RequireComponent<SpriteVisualComponent>(*layers.overlay).SetTint(ui_colors::White);
    layers.overlay->SetZIndex(HeadOverlayZ);
    ShowTintedHead(layers, art, ambientColor);
}

void ShowTintedHead(NoteVisualLayers &layers, const TintedHeadArt &art, const Color ambientColor)
{
    const Size size = art.head.size;
    layers.diameter = size.width;
    // The root's pivot is its centre, so the note keeps its place on the lane.
    layers.root->SetSize({size.width, size.width});
    layers.ambient->SetBounds({0.0F, 0.0F, size.width, size.height});
    auto &head = RequireComponent<SpriteVisualComponent>(*layers.ambient);
    head.SetImage(art.head.image);
    head.SetTint(ambientColor);
    layers.overlay->SetBounds({0.0F, 0.0F, size.width, size.height});
    RequireComponent<SpriteVisualComponent>(*layers.overlay).SetImage(art.overlay);
}

void CreateUprightHead(NoteVisualLayers &layers, const NoteSprite &head)
{
    const float diameter = layers.diameter;
    layers.ambient = CreateSprite(*layers.root, {0.0F, 0.0F, head.size.width, head.size.height}, head.image,
                                   "AmbientHead");
    RequireComponent<SpriteVisualComponent>(*layers.ambient).SetTint(ui_colors::White);
    layers.ambient->SetZIndex(HeadZ);
    // Keep the art upright inside Taiko's clockwise-rotated lane, like the judgement wording.
    layers.ambient->SetPivot(PlatePivot(head.size));
    layers.ambient->SetPosition({diameter * 0.5F, diameter * 0.5F});
    layers.ambient->Transform().SetRotationRollPitchYaw(0.0F, 0.0F, HalfPi);
}

void CreateFocusProcessing(NoteVisualLayers &layers, Visual2DNode &hudRoot, const NoteSprite &processing,
                           const NoteId id)
{
    layers.processingSize = processing.size;
    layers.processing = CreateSprite(hudRoot, {0.0F, 0.0F, layers.processingSize.width, layers.processingSize.height},
                                      processing.image, std::format("Hud.Focus.{}", id));
    layers.processing->SetPivot(PlatePivot(layers.processingSize));
    layers.processing->SetZIndex(ProcessingZ);
    layers.processing->SetVisible(false);
}

void CreateHitCounter(NoteVisualLayers &layers, Visual2DNode &hudRoot, const NoteSprite &counter,
                      const UiFonts &fonts, const NoteId id)
{
    layers.counter = CreateSprite(hudRoot, {0.0F, 0.0F, counter.size.width, counter.size.height}, counter.image,
                                   std::format("Hud.Hits.{}", id));
    layers.counter->SetZIndex(CounterZ);
    layers.counter->SetVisible(false);
    layers.counterText = CreateLabel(*layers.counter, {}, L"", "RemainingHits");
    auto &text = RequireComponent<TextVisualComponent>(*layers.counterText);
    auto face = fonts.Number(CounterFontWeight);
    text.SetFont(std::move(face.font));
    text.SetFontWeight(face.weight);
    text.SetTextColor(ui_colors::White);
    text.SetHorizontalAlignment(TextAlignment::Center);
}

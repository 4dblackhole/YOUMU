#pragma once

#include "Common/RhythmTypes.h"
#include "Mode/Submodules/NoteVisualKind.h"
#include "PhantomCore.h"
#include "Presentation/UiFonts.h"

#include <vector>

// The art and nodes of one note visual, and the helpers the note looks build them with. GameplayNoteView owns
// the art and the layers; the nodes belong to its Canvas.

// A skin image and its in-game size.
struct NoteSprite
{
    PhantomCore::ImageHandle image{};
    PhantomCore::Size size{};
};

// A circle head tinted with the note's Ambient color, and the untinted overlay drawn over it.
struct TintedHeadArt
{
    NoteSprite head;
    PhantomCore::ImageHandle overlay{};
};

// The body and tail behind a long note's head, each with an untinted overlay.
struct LongPartArt
{
    NoteSprite body, tail;
    PhantomCore::ImageHandle bodyOverlay{}, tailOverlay{};
};

// The upright head of a balloon or DengDeng and the HUD-level art it shows while it is hit.
struct FocusNoteArt
{
    NoteSprite head, processing;
};

// Every image a note visual uses, with the sizes it needs, resolved once in GameplayNoteView::Initialize.
struct NoteArt
{
    TintedHeadArt note, bigNote;
    LongPartArt parts, bigParts;
    NoteSprite tick, buzzTick;
    FocusNoteArt balloon, dengDeng;
    NoteSprite counter;
    NoteSprite measureLine;
};

struct TimedVisual
{
    RhythmTime timing{};
    // The note root's or the lane root's child; the Canvas owns it.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> node;
};

class IFocusNoteLook;

// The nodes of one note. The lane-level ones sit under root, a child of the note view's lane layer; processing and
// counter sit on the Canvas root above the lane. The Canvas owns them all; GameplayNoteView removes them.
struct NoteVisualLayers
{
    // The nodes below are borrowed from the Canvas like root; GameplayNoteView drops the layers before it removes them.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> root;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> ambient; // The head.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> overlay; // The head's untinted overlay; none on an upright head.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> body; // Long-note parts; none on a note without them.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> bodyOverlay; // The same.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> tail; // The same.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> tailOverlay; // The same.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> processing; // A focus note's HUD-level art.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> counter; // The remaining-hit badge of a note that counts hits.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> counterText; // The badge's number.
    std::vector<TimedVisual> ticks;
    PhantomCore::ImageHandle tickImage{};
    PhantomCore::Size tickSize{};
    RhythmTime timing{};
    RhythmTime endTime{};
    // A balloon or DengDeng's look, a constant of NoteLooks.cpp; none for a note that passes the judgement point.
    // style-allow(raw-pointer-member): static table
    const IFocusNoteLook *focus{};
    PhantomCore::Size processingSize{};
    NoteVisualKind visualKind{NoteVisualKind::Unknown}; // The look the head shows now.
    float diameter{};
    float bodyWidth{};
    float tailWidth{};
    float tailHeight{};
    std::uint64_t presentedGeneration{};
};

// Body and tail behind the head, Ambient-colored with untinted overlays, and the tick art they use.
void CreateLongNoteParts(NoteVisualLayers &layers, const LongPartArt &parts, const NoteSprite &tick,
                         PhantomCore::Color ambientColor);
// The head tinted with ambientColor and its untinted overlay.
void CreateTintedHead(NoteVisualLayers &layers, const TintedHeadArt &art, PhantomCore::Color ambientColor);
// Gives the head CreateTintedHead made this art and colour, and the note its size, around the same centre.
void ShowTintedHead(NoteVisualLayers &layers, const TintedHeadArt &art, PhantomCore::Color ambientColor);
// Balloon/DengDeng art without an overlay, kept upright inside the rotated lane.
void CreateUprightHead(NoteVisualLayers &layers, const NoteSprite &head);
// HUD-level processing art a balloon or DengDeng shows while it is hit.
void CreateFocusProcessing(NoteVisualLayers &layers, PhantomCore::Visual2DNode &hudRoot, const NoteSprite &processing,
                           NoteId id);
// HUD-level remaining-hit badge.
void CreateHitCounter(NoteVisualLayers &layers, PhantomCore::Visual2DNode &hudRoot, const NoteSprite &counter,
                      const UiFonts &fonts, NoteId id);

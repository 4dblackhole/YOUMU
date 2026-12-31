#pragma once

#include "Mode/Submodules/NoteVisualKind.h"
#include "PhantomCore.h"

#include <span>
#include <string>
#include <string_view>

// Client-only presentation registered per game mode id. Judgement, notes and
// input layouts stay in YOUMU.Modes; an entry only names the skin keys, note
// colours, key editor and captions the Client shows for that mode. A supported
// mode without an entry plays without built-in hit sounds and with untinted
// notes, edits its keys as inline rows in the Input tab and shows the binding
// display names declared by its layout.
// Entries are defined in ModePresentation.cpp.

struct ModeBindingCaption
{
    std::string_view id;
    std::string_view textKey;
};

// One decoded sample shared by every sound id in the list.
struct ModeHitSoundFile
{
    std::span<const char *const> soundIds;
    std::string_view skinSound; // The [HitSounds] key of skin.ini: <mode id>.<name>.
};

// One binding column of a key overlay, in the layout's binding order: the gameplay
// input panel's key face, its tint and its bounds in that panel's pixels. The column
// head draws the face at a common height, keeping the faces' vertical offsets.
struct ModeKeyOverlayFace
{
    std::string_view skinImage;
    PhantomCore::Color tint;
    PhantomCore::Rect sourceBounds;
};

// A centred key settings modal opened from one card in the options Input section.
struct ModeKeyOverlay
{
    std::string_view nodePrefix;
    std::string_view titleTextKey;
    std::span<const ModeKeyOverlayFace> faces;
};

// The colour that tints the grey note art of one kind.
struct ModeNoteColor
{
    NoteVisualKind kind{};
    PhantomCore::Color color;
};
struct ModeNoteColors
{
    PhantomCore::Color standard; // Kinds that byKind does not list.
    std::span<const ModeNoteColor> byKind;
};

struct ModePresentation
{
    std::string_view modeId;
    std::span<const ModeHitSoundFile> hitSounds;
    // style-allow(raw-pointer-member): static table
    const ModeKeyOverlay *keyOverlay{};
    std::span<const ModeBindingCaption> bindingCaptions;
    ModeNoteColors noteColors;
};

extern const ModePresentation TaikoPresentation;

// The text key of a mode's name: Modes.<mode id>.
[[nodiscard]] inline std::string ModeNameTextKey(const std::string_view modeId)
{
    return "Modes." + std::string(modeId);
}

[[nodiscard]] std::span<const ModePresentation *const> ModePresentations() noexcept;
[[nodiscard]] const ModePresentation *FindModePresentation(std::string_view modeId) noexcept;
// White (no tint) for a mode without an entry.
[[nodiscard]] PhantomCore::Color NoteColor(std::string_view modeId, NoteVisualKind kind) noexcept;

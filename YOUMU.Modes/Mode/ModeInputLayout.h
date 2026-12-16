#pragma once
#include "Common/RhythmTypes.h"
#include "Mode/PlayOptions.h"
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// Stable identifiers belong to the mode. The first key is primary; the
// remaining keys are auxiliary. PhysicalKey contains a Win32 Virtual-Key.
struct ModeInputBinding
{
    std::string id, displayName;
    NoteAction action{};
    std::vector<PhysicalKey> keys;
    std::size_t laneIndex{};
};
using InputKeyOverrides = std::map<std::string, std::vector<PhysicalKey>>;
struct ModeInputLayout
{
    std::string modeId;
    std::vector<ModeInputBinding> bindings;
    // Any slot, the primary included, may hold 0 (unassigned). A binding whose
    // slots are all unassigned receives no input.
    bool allowUnassignedKeys{};
};
struct PlaySessionOptions
{
    RhythmDuration globalOffset{};
    InputKeyOverrides inputKeys;
    PlayOptions play;
};
// Every binding's key slots by its id, unassigned ones (0) included.
[[nodiscard]] InputKeyOverrides KeysOf(const ModeInputLayout &layout);
// The action of every assigned key.
[[nodiscard]] std::map<PhysicalKey, NoteAction> InputMappingOf(const ModeInputLayout &layout);
// Keys no play input may use: outside the Virtual-Key range, ESC, Space and F7.
[[nodiscard]] bool IsReservedGameControlKey(PhysicalKey key) noexcept;
// Resolve and validate before publishing settings or constructing a session: the layout with the player's keys,
// or why those keys do not fit it (an unknown binding, a wrong key count, a reserved or repeated key).
[[nodiscard]] std::variant<ModeInputLayout, std::string> ResolveInputLayout(ModeInputLayout defaults,
                                                                            const InputKeyOverrides &overrides);
// Keeps the first `keys` assigned keys of each binding, in slot order, and unassigns (0) the rest; the slot count
// stays. Used for Taiko's max strokes play option. Refuses 0 keys, and a layout that would have to unassign a slot it
// cannot leave empty, with the reason; validated options on Taiko's layout never reach either.
[[nodiscard]] std::variant<ModeInputLayout, std::string> LimitKeysPerBinding(ModeInputLayout layout,
                                                                             std::size_t keys);

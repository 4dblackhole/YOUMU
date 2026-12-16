#include "Mode/ModeInputLayout.h"
#include <algorithm>
#include <array>
#include <set>

namespace
{
// The Virtual-Key range a play key may use, and the game controls inside it: ESC (pause), Space and F7 (performance
// display).
constexpr PhysicalKey FirstPlayKey = 8, LastPlayKey = 254;
constexpr std::array<PhysicalKey, 3> GameControlKeys{27, 32, 0x76};

// Overrides may leave slots unassigned only when the layout allows it.
[[nodiscard]] bool HasValidKeyCount(std::size_t slots, std::size_t keyCount, bool allowUnassignedKeys)
{
    if (keyCount == 0 || keyCount > slots)
        return false;
    return allowUnassignedKeys || keyCount == slots;
}
} // namespace

InputKeyOverrides KeysOf(const ModeInputLayout &layout)
{
    InputKeyOverrides keys;
    for (const auto &binding : layout.bindings)
        keys.emplace(binding.id, binding.keys);
    return keys;
}

std::map<PhysicalKey, NoteAction> InputMappingOf(const ModeInputLayout &layout)
{
    std::map<PhysicalKey, NoteAction> mapping;
    for (const auto &binding : layout.bindings)
        for (const auto key : binding.keys)
            if (key != 0)
                mapping.emplace(key, binding.action);
    return mapping;
}

bool IsReservedGameControlKey(PhysicalKey key) noexcept
{
    if (key < FirstPlayKey || key > LastPlayKey)
        return true;
    return std::ranges::find(GameControlKeys, key) != GameControlKeys.end();
}

std::variant<ModeInputLayout, std::string> ResolveInputLayout(ModeInputLayout layout,
                                                              const InputKeyOverrides &overrides)
{
    for (const auto &[id, keys] : overrides)
    {
        auto found = std::ranges::find(layout.bindings, id, &ModeInputBinding::id);
        if (found == layout.bindings.end() ||
            !HasValidKeyCount(found->keys.size(), keys.size(), layout.allowUnassignedKeys))
            return "Unknown input binding or incorrect key count: " + id;
        const auto slots = found->keys.size();
        found->keys = keys;
        found->keys.resize(slots, 0);
    }
    std::set<PhysicalKey> used;
    for (const auto &binding : layout.bindings)
    {
        if (binding.keys.empty())
            return "An input binding needs at least one key slot.";
        if (binding.keys.front() == 0 && !layout.allowUnassignedKeys)
            return "The primary key cannot be empty.";
        for (const auto key : binding.keys)
        {
            if (key == 0 && layout.allowUnassignedKeys) continue;
            // Preserve the pause control and the global performance-display shortcut. The Client keeps its
            // configurable restart key apart from every play key itself.
            if (IsReservedGameControlKey(key))
                return "This key is reserved for game controls.";
            if (!used.insert(key).second)
                return "Each input in a mode must use a different key.";
        }
    }
    return layout;
}

std::variant<ModeInputLayout, std::string> LimitKeysPerBinding(ModeInputLayout layout, const std::size_t keys)
{
    if (keys == 0)
        return "A binding must keep at least one key.";
    for (auto &binding : layout.bindings)
    {
        std::size_t kept = 0;
        for (auto &key : binding.keys)
        {
            if (key == 0)
                continue;
            if (kept < keys)
            {
                ++kept;
                continue;
            }
            // Only a layout with empty slots can lose a key; elsewhere every slot must hold one.
            if (!layout.allowUnassignedKeys)
                return "This input layout cannot leave key slots unassigned.";
            key = 0;
        }
    }
    return layout;
}

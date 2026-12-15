#pragma once
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include "Taiko/Submodules/TaikoSoundIds.h"
#include <array>
#include <string>
#include <string_view>
#include <vector>

// The note tools' groups: the W side's tools 1..5, in this order. A group's tools are its variants.
enum class Group
{
    Small,
    Big,
    Roll,
    Focus,
    Buzz
};
inline constexpr std::size_t GroupCount = 5;
struct Tool
{
    int id;
    TaikoNoteType note;
    Group group;
    TaikoAction buzzAction{TaikoAction::Don};
};
constexpr Tool Define(TaikoNoteType type, Group group)
{
    return {static_cast<int>(type), type, group};
}
using Type = TaikoNoteType;
// The Kat Buzz tool's ID, an editor tool only. Both Buzz tools serialize persisted ID 17 (Buzz).
inline constexpr int KatBuzzTool = 18;
// The Q side's tools 1 and 2: Select picks notes and ranges; Inspect picks one note by a click. No note uses either ID.
inline constexpr int SelectToolId = 0, InspectToolId = 19;
inline constexpr std::array SelectTools{SelectToolId, InspectToolId};
inline constexpr std::array Tools{
    Define(Type::Don, Group::Small),
    Define(Type::Kat, Group::Small),
    Define(Type::BigDon, Group::Big),
    Define(Type::BigKat, Group::Big),
    Define(Type::Purple, Group::Big),
    Define(Type::Roll, Group::Roll),
    Define(Type::BigRoll, Group::Roll),
    Define(Type::TickRoll, Group::Roll),
    Define(Type::BigTickRoll, Group::Roll),
    Define(Type::Balloon, Group::Focus),
    Define(Type::DengDeng, Group::Focus),
    Define(Type::Buzz, Group::Buzz),
    Tool{KatBuzzTool, Type::Buzz, Group::Buzz, TaikoAction::Kat},
};
constexpr const Tool *Find(int id) noexcept
{
    for (const auto &tool : Tools)
        if (tool.id == id)
            return &tool;
    return nullptr;
}
constexpr int NextInGroup(int id) noexcept
{
    const auto *current = Find(id);
    if (!current)
        return id;
    const auto index = static_cast<std::size_t>(current - Tools.data());
    for (std::size_t offset = 1; offset <= Tools.size(); ++offset)
    {
        const auto &next = Tools[(index + offset) % Tools.size()];
        if (next.group == current->group)
            return next.id;
    }
    return id;
}
inline std::wstring_view Name(int id, const std::array<std::wstring_view, Tools.size()> &names) noexcept
{
    for (std::size_t i = 0; i < Tools.size(); ++i)
        if (Tools[i].id == id)
            return names[i];
    return {};
}
inline bool UsesHitCount(int id) noexcept
{
    const auto *tool = Find(id);
    if (!tool)
        return false;
    const bool roll = tool->note == Type::Roll || tool->note == Type::BigRoll;
    return roll || tool->note == Type::Balloon || tool->note == Type::DengDeng;
}
inline bool UsesTickDivision(int id) noexcept
{
    const auto *tool = Find(id);
    if (!tool)
        return false;
    const bool tickRoll = tool->note == Type::TickRoll || tool->note == Type::BigTickRoll;
    return tickRoll || tool->note == Type::Buzz;
}
inline std::vector<std::string> ExtraData(const Tool &tool)
{

    if (tool.note != Type::Buzz)
        return {};
    return {std::string(Action) + (tool.buzzAction == TaikoAction::Kat ? "=Kat" : "=Don"),
            std::string(TickDivision) + "=16"};
}

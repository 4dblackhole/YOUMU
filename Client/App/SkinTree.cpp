#include "App/SkinTree.h"

#include <algorithm>
#include <array>

namespace
{
    using skin_tree::Group;

    // The elements named `elements` or below it are at `place`, with the rest of their name after it. The longest name
    // that fits decides. A new game mode adds its section's rows here and its groups to GroupTable.
    struct Rule
    {
        std::string_view elements;
        std::string_view place;
    };
    constexpr std::array Rules{
        Rule{"Logo", "Title"},
        Rule{"Logo.Menu.ButtonSelected", "Title.Menu.Button"},
        Rule{"MusicSelect", "MusicSelect"},
        Rule{"MusicSelect.Detail.JacketEmpty", "MusicSelect.Detail.Jacket"},
        Rule{"MusicSelect.SongCardFocused", "MusicSelect.SongCard"},
        Rule{"MusicSelect.DifficultySelected", "MusicSelect.Difficulty"},
        Rule{"Loading", "Loading"},
        Rule{"Result", "Result"},
        Rule{"Options", "Options"},
        Rule{"Options.RailButton.On", "Options.RailButton"},
        Rule{"Options.Keys.Slot.Main", "Options.Keys.Slot"},
        Rule{"Options.Keys.Slot.Sub", "Options.Keys.Slot"},
        Rule{"Options.Keys.Slot.Empty", "Options.Keys.Slot"},
        Rule{"Options.Keys.Slot.Waiting", "Options.Keys.Slot"},
        Rule{"Editor", "Editor"},
        Rule{"Common", "Common"},
        // What every game mode's play screen shows.
        Rule{"InGame", "Play"},
        Rule{"InGame.Hud.HpGauge", "Play.HpGauge"},
        Rule{"InGame.Hud.HpGauge.FillLow", "Play.HpGauge.Fill"},
        Rule{"InGame.Hud.HpGauge.FillClear", "Play.HpGauge.Fill"},
        Rule{"InGame.Fail.WordUpper", "Play.Fail.Word"},
        Rule{"InGame.Fail.WordLower", "Play.Fail.Word"},
        Rule{"InGame.PauseBackdrop", "Play.Pause.Backdrop"},
        Rule{"InGame.Skip", "Play.Pause.Skip"},
        Rule{"Taiko.note", "Taiko.Notes.Note"},
        Rule{"Taiko.noteoverlay", "Taiko.Notes.Note"},
        Rule{"Taiko.bignote", "Taiko.Notes.BigNote"},
        Rule{"Taiko.bigcircleoverlay", "Taiko.Notes.BigNote"},
        Rule{"Taiko.LNBody", "Taiko.Notes.LongNote"},
        Rule{"Taiko.LNBodyOverlay", "Taiko.Notes.LongNote"},
        Rule{"Taiko.LNTail", "Taiko.Notes.LongNote"},
        Rule{"Taiko.LNTailOverlay", "Taiko.Notes.LongNote"},
        Rule{"Taiko.BigLNBody", "Taiko.Notes.BigLongNote"},
        Rule{"Taiko.BigLNBodyOverlay", "Taiko.Notes.BigLongNote"},
        Rule{"Taiko.BigLNTail", "Taiko.Notes.BigLongNote"},
        Rule{"Taiko.BigLNTailOverlay", "Taiko.Notes.BigLongNote"},
        Rule{"Taiko.Balloon", "Taiko.Notes.Balloon"},
        Rule{"Taiko.BalloonProcessing", "Taiko.Notes.Balloon"},
        Rule{"Taiko.DengDeng", "Taiko.Notes.DengDeng"},
        Rule{"Taiko.DengDengProcessing", "Taiko.Notes.DengDeng"},
        Rule{"Taiko.TickMarker", "Taiko.Notes.Tick"},
        Rule{"Taiko.BuzzTickDiamond", "Taiko.Notes.BuzzTick"},
        Rule{"Taiko.MeasureLine", "Taiko.Notes.MeasureLine"},
        Rule{"Taiko.Lane", "Taiko.Gear.Lane"},
        Rule{"Taiko.LaneLight", "Taiko.Gear.LaneLight"},
        Rule{"Taiko.Gear", "Taiko.Gear"},
        Rule{"Taiko.JudgementCircle", "Taiko.Circle.JudgementCircle"},
        Rule{"Taiko.Highlight", "Taiko.Circle.Highlight"},
        Rule{"Taiko.InputPanel", "Taiko.Keys.Panel"},
        Rule{"Taiko.KeyButtonLeftDon", "Taiko.Keys.LeftDon"},
        Rule{"Taiko.KeyButtonLeftKat", "Taiko.Keys.LeftKat"},
        Rule{"Taiko.KeyButtonRightDon", "Taiko.Keys.RightDon"},
        Rule{"Taiko.KeyButtonRightKat", "Taiko.Keys.RightKat"},
        Rule{"Taiko.KeyLight", "Taiko.Keys.Light"},
        Rule{"Taiko.KeyPressFlash", "Taiko.Keys.PressFlash"},
        Rule{"Taiko.KeySubPressFlash", "Taiko.Keys.SubPressFlash"},
        Rule{"Taiko.Judgements", "Taiko.Judgements"},
        // The word of a recovery is the same word in other colours.
        Rule{"Taiko.Judgements.Recovery", "Taiko.Judgements"},
        Rule{"HitSounds.Taiko", "Taiko.HitSounds"},
        Rule{"HitSounds.Taiko.BalloonPop", "Taiko.HitSounds.Pop"}};

    constexpr std::array GroupTable{Group{skin_tree::Whole, {}},
                                    Group{"Menus", skin_tree::Whole},
                                    Group{"Title", "Menus"},
                                    Group{"MusicSelect", "Menus"},
                                    Group{"Loading", "Menus"},
                                    Group{"Result", "Menus"},
                                    Group{"Options", "Menus"},
                                    Group{"Editor", "Menus"},
                                    Group{"Common", "Menus"},
                                    Group{"Play", skin_tree::Whole},
                                    Group{"Play.Hud", "Play"},
                                    Group{"Play.HpGauge", "Play"},
                                    Group{"Play.Progress", "Play"},
                                    Group{"Play.Pause", "Play"},
                                    Group{"Play.Fail", "Play"},
                                    Group{"Taiko", skin_tree::Whole},
                                    Group{"Taiko.Notes", "Taiko"},
                                    Group{"Taiko.Gear", "Taiko"},
                                    Group{"Taiko.Circle", "Taiko"},
                                    Group{"Taiko.Keys", "Taiko"},
                                    Group{"Taiko.Judgements", "Taiko"},
                                    Group{"Taiko.HitSounds", "Taiko"}};

    // The keys of a section that skins made before it wrote under another one.
    struct Former
    {
        std::string_view section;
        std::string_view before;
    };
    constexpr std::array Formers{Former{"Taiko", "InGame"}};

    // A picture of a state belongs to the picture it is a state of.
    constexpr std::array<std::string_view, 4> States{".Hovered", ".Pressed", ".Disabled", ".Selected"};

    // Whether name is `under` or continues it after a dot.
    [[nodiscard]] bool Continues(const std::string_view name, const std::string_view under) noexcept
    {
        return name.starts_with(under) && (name.size() == under.size() || name[under.size()] == '.');
    }

    [[nodiscard]] const Rule *RuleOf(const std::string_view element) noexcept
    {
        const Rule *best = nullptr;
        for (const Rule &rule : Rules)
            if (Continues(element, rule.elements) && (!best || rule.elements.size() > best->elements.size()))
                best = &rule;
        return best;
    }
} // namespace

std::span<const skin_tree::Group> skin_tree::Groups() noexcept
{
    return GroupTable;
}

std::size_t skin_tree::OrderOf(const std::string_view element) noexcept
{
    const Rule *const rule = RuleOf(element);
    return rule == nullptr ? Rules.size() : static_cast<std::size_t>(rule - Rules.data());
}

bool skin_tree::IsSection(const std::string_view section) noexcept
{
    return std::ranges::any_of(Rules, [section](const Rule &rule) { return Continues(rule.elements, section); });
}

std::string_view skin_tree::FormerSection(const std::string_view section) noexcept
{
    const auto found = std::ranges::find(Formers, section, &Former::section);
    return found == Formers.end() ? std::string_view{} : found->before;
}

std::string skin_tree::ElementOf(const std::string_view section, const std::string_view key)
{
    const auto named = [key](const std::string_view of) { return std::string(of) + "." + std::string(key); };
    for (const Former &former : Formers)
        if (former.before == section)
            if (auto element = named(former.section); RuleOf(element) != nullptr)
                return element;
    return named(section);
}

std::string skin_tree::PlaceOf(std::string_view element)
{
    for (auto state = States.begin(); state != States.end();)
    {
        if (!element.ends_with(*state))
        {
            ++state;
            continue;
        }
        element.remove_suffix(state->size());
        state = States.begin();
    }
    const Rule *const rule = RuleOf(element);
    if (rule == nullptr)
        return std::string(element);
    return std::string(rule->place) + std::string(element.substr(rule->elements.size()));
}

std::string_view skin_tree::Above(const std::string_view place) noexcept
{
    if (const auto group = std::ranges::find(GroupTable, place, &Group::name); group != GroupTable.end())
        return group->above;
    const auto dot = place.rfind('.');
    return dot == std::string_view::npos ? Whole : place.substr(0, dot);
}

bool skin_tree::IsWithin(std::string_view place, const std::string_view ancestor) noexcept
{
    while (!place.empty() && place != ancestor)
        place = Above(place);
    return !place.empty();
}

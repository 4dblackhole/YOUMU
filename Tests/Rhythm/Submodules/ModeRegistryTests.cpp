#include "Mode/PlayGameModeFactory.h"
#include "TestSupport.h"

#include <set>

namespace tests
{
    void TestPlayGameModeRegistry()
    {
        // Every registered entry must construct the mode it names, and the
        // settings screen must receive exactly one valid default layout per mode.
        const auto layouts = AvailableInputLayouts();
        Require(!layouts.empty(), "At least one playable mode must be registered.");
        std::set<std::string> ids;
        for (const auto &layout : layouts)
        {
            Require(ids.insert(layout.modeId).second, "Each registered mode must be listed once: " + layout.modeId);
            Require(IsSupportedPlayGameMode(layout.modeId), "A listed layout must name a supported mode.");
            const auto mode = TryCreatePlayGameMode(layout.modeId);
            Require(mode != nullptr, "A listed mode must construct: " + layout.modeId);
            Require(mode->Id() == layout.modeId && mode->InputLayout().modeId == layout.modeId,
                    "The registry id, the mode id and its layout id must agree: " + layout.modeId);
            Require(!layout.bindings.empty(), "A playable mode must declare at least one input binding.");
            Require(std::holds_alternative<ModeInputLayout>(ResolveInputLayout(layout, {})),
                    "A mode's default layout must resolve: " + layout.modeId);
            // Whether Auto can be chosen and whether there is a play to show are one answer.
            PatternDocument pattern;
            pattern.mode = layout.modeId;
            const auto opened = mode->CreateSession(pattern);
            Require(opened.Succeeded() && mode->CreateAutoPlay(*opened.session).has_value() == CanAutoPlay(layout.modeId),
                    "A mode says it can play itself exactly when it does: " + layout.modeId);
            PlayOptions options;
            options.autoPlay = options.mirror = true;
            Require(PlayOptionsIn(layout.modeId, options).autoPlay == CanAutoPlay(layout.modeId) &&
                        !PlayOptionsIn(layout.modeId, PlayOptions{}).autoPlay,
                    "Auto stays as chosen in a mode that can play itself: " + layout.modeId);
        }

        for (const std::string_view unknown : {"", "Unknown", "taiko"})
        {
            Require(!IsSupportedPlayGameMode(unknown), "Mode ids are exact registry keys.");
            Require(!TryCreatePlayGameMode(unknown), "Creating an unregistered mode must fail before a session exists.");
            PlayOptions options;
            options.autoPlay = options.mirror = true;
            const auto there = PlayOptionsIn(unknown, options);
            Require(!CanAutoPlay(unknown) && !there.autoPlay && there.mirror,
                    "Only Auto is off where the mode cannot play itself.");
        }

        PatternDocument unregistered;
        unregistered.mode = "Unknown";
        Require(!CountPlayableNotes(unregistered).has_value(),
                "Song selection must not count notes for a mode it cannot play.");
    }
}

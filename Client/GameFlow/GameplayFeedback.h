#pragma once
#include "Note/Submodules/NoteTypes.h"
#include <variant>

// The play screen drops its transient visuals (a Retry or restart, a Resume/Rewind seek, a Debug rewind).
// Judgements and score are not touched by it.
struct GameplayVisualReset
{
};

// One note-processing step: a judged key edge, or the clock passing notes.
struct GameplayNoteFeedback
{
    bool keyPressed{}; // The result answers a key press (key beam and judgement word follow the press).
    NoteProcessResult result;
};

// What the controller hands the play screen per step, in processing order.
using GameplayFeedback = std::variant<GameplayVisualReset, GameplayNoteFeedback>;

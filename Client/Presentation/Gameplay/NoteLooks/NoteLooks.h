#pragma once

#include "INoteLook.h"
#include "Mode/Submodules/NoteVisualKind.h"

// The look of a note visual kind. The looks are constants that live for the whole program, so a note's layers
// may keep the focus look they return.
[[nodiscard]] const INoteLook &NoteLookFor(NoteVisualKind kind) noexcept;

#pragma once
#include "Texts/TextCatalog.h"

// The rows' names are skin images (InGame Pause.Resume and the others), not text.
struct PauseTextSet
{
    std::wstring_view resumeValueFormat, rewindValueFormat, preparing, title;
};
PauseTextSet Pause(const TextCatalog &texts);

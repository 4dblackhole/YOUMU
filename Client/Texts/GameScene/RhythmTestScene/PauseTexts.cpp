#include "PauseTexts.h"

PauseTextSet Pause(const TextCatalog &texts)
{
    return {texts.Get("Pause.resumeValueFormat"), texts.Get("Pause.rewindValueFormat"), texts.Get("Pause.preparing"),
            texts.Get("Pause.title")};
}

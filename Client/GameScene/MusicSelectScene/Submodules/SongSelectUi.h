#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiFonts.h"
#include "Presentation/UiTooltip.h"
#include "Texts/TextCatalog.h"

// What the parts of song select draw with. Everything here outlives them: the skin, fonts and texts are the game
// client's, the visuals the engine's, and the tooltip belongs to MusicSelectView, which owns the parts.
struct SongSelectUi
{
    PhantomCore::ScreenVisual2DManager &visuals;
    const SkinSetSelection &skin;
    const UiFonts &fonts;
    const TextCatalog &texts;
    UiTooltip &tooltip;
};

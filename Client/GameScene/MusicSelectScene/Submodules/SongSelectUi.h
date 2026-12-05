#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiTheme.h"
#include "Presentation/UiKit.h"
#include "Texts/TextCatalog.h"

// What the parts of song select draw with. Everything here outlives them: the skin, theme and texts are the game
// client's, the visuals the engine's, and the tooltip belongs to MusicSelectView, which owns the parts.
struct SongSelectUi
{
    PhantomCore::ScreenVisual2DManager &visuals;
    const SkinSetSelection &skin;
    const UiTheme &theme;
    const TextCatalog &texts;
    PhantomCore::Tooltip &tooltip;
};

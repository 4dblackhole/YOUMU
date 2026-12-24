#pragma once
#include "PhantomCore.h"
#include "Texts/TextCatalog.h"

// The BG's position on the Metadata tab: dragged in its preview (one edit at the release, Escape puts it back), typed
// into X and Y, and taken back to 0 by Center; a chart saved without touching it keeps its fractions.
void TestEditorBackgroundDrag(const PhantomCore::EngineServices &services, TextCatalog &texts);

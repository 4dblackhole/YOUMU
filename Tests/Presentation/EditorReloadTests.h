#pragma once
#include "PhantomCore.h"
#include "Texts/TextCatalog.h"

// The chart's files on disk: looked for once on entry and on Ctrl+L, never while frames play; Ctrl+L reads the YMP,
// YME and YMM again (after asking about unsaved edits) and shows a BG added, written again or removed outside.
void TestEditorReload(const PhantomCore::EngineServices &services, TextCatalog &texts);

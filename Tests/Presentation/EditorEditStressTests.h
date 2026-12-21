#pragma once
#include "PhantomCore.h"
#include "Texts/TextCatalog.h"

// Repeated effect edits on a long chart with many effects: Shift-selecting the effect rows of hundreds of measures,
// Delete, Undo and Redo, each followed by the frame that shows it. services: the runner's.
void TestEditorEditStress(const PhantomCore::EngineServices &services, TextCatalog &texts);

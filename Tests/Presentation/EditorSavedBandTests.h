#pragma once
#include "PhantomCore.h"
#include "Texts/TextCatalog.h"

// The band a save shows over the editor (EditorSavedBand): when it shows, what it says, its time, and that it takes no
// press. services: the runner's; the input host and the images are the test's own.
void TestEditorSavedBand(const PhantomCore::EngineServices &services, TextCatalog &texts);

#pragma once
#include "App/OptionSettings.h"
#include "PhantomCore.h"
#include "Submodules/EditorView.h"
#include "Submodules/EditorWorkspace.h"
#include "Texts/TextCatalog.h"

// The editor arrangement the player changes in the editor, between the editor and Option.ini ([Editor]): the divider's
// height and the Preview switch (the view's) and the effect rows' order (the workspace's). It is the one place that
// saves them, together, so one change is one save; a divider being dragged saves when it settles.
class EditorLayoutSetting final
{
  public:
    // options and texts are the game client's (they outlive every Scene).
    EditorLayoutSetting(OptionSettings &options, const TextCatalog &texts);
    // Gives the workspace the saved rows' order and the view the saved divider height and Preview switch.
    void Open(EditorWorkspace &workspace, EditorView &view);
    // Saves the arrangement when it is not the one last offered; a save that fails shows in the status line and the
    // log, and is not tried again until the arrangement changes again. What it saves still works until the editor
    // closes.
    void Save(EditorWorkspace &workspace, const EditorView &view);

  private:
    PhantomCore::Borrowed<OptionSettings> options_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    EditorLayoutSettings offered_;
};

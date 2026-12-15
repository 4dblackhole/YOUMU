#pragma once
#include "App/OptionSettings.h"
#include "PhantomCore.h"
#include "Submodules/EditorWorkspace.h"
#include "Texts/TextCatalog.h"

// The effect rows' order between the editor and Option.ini ([Editor] RowOrder): the editor opens with the saved order,
// and an order the player changed is saved once.
class EditorRowOrderSetting final
{
  public:
    // options and texts are the game client's (they outlive every Scene).
    EditorRowOrderSetting(OptionSettings &options, const TextCatalog &texts);
    // Gives the workspace the saved order.
    void Open(EditorWorkspace &workspace);
    // Saves the workspace's order when it is not the one last offered; a save that fails shows in the status line and
    // is not tried again until the order changes again.
    void Save(EditorWorkspace &workspace);

  private:
    PhantomCore::Borrowed<OptionSettings> options_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    EditorRowOrder offered_;
};

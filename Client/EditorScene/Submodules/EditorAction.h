#pragma once
#include "EditorScene/Submodules/EditorMessage.h"
#include <functional>
#include <optional>
#include <string>

class EditorView;
class EditorWorkspace;
class TextCatalog;

// What an editor control works on, lent by the view each time the control's action runs. The view keeps the
// actions of a build (its controls and field commits) until a later Update, so an action that captured the view, a
// tab or a channel (all owned by the view) would point back at its own owner. Actions capture values, or drafts the
// workspace owns, and reach the view, the workspace and the texts through this.
struct EditorActionContext
{
    EditorView &view; // style-allow(reference-member): one call
    EditorWorkspace &state; // style-allow(reference-member): one call
    TextCatalog &texts; // style-allow(reference-member): one call
};

using EditorAction = std::function<void(const EditorActionContext &)>;
// A field's commit: why it rejects the typed text (UTF-8), or nothing when it takes it.
using EditorFieldCommit = std::function<std::optional<EditorMessage>(const EditorActionContext &, const std::string &)>;
// Called with a field's text after every change, before its commit.
using EditorFieldTyping = std::function<void(const EditorActionContext &, const std::string &)>;

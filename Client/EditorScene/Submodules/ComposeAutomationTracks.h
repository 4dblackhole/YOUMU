#pragma once
#include "ComposeAutomationTrack.h"
#include "Modes/IEditorContext.h"
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>

// The automation tracks the views read, kept for one edit of one document (EditorDocumentKey): the graphs, the heads,
// the note panel and the transport read the same track, built once for each edit. A track is built when it is first
// asked for after the document changed, not when the document changes.
class ComposeAutomationTracks final
{
  public:
    // The track of `type` and `target` (of every target when anyTarget) in `document`, which `key` names. It stays
    // valid until a call with another key; a caller holds it only while the document is unchanged (within one build).
    [[nodiscard]] const ComposeAutomationTrack &Track(const IEditorDocument &document, EditorDocumentKey key,
                                                      EffectCommandType type, std::string_view target, bool anyTarget);

  private:
    // Which lane a track is: its type, whether it takes every target, and its target (empty when it takes every one).
    using Lane = std::tuple<EffectCommandType, bool, std::string>;

    std::optional<EditorDocumentKey> key_;
    // Node-based, so a track already lent stays where it is while another is added.
    std::map<Lane, ComposeAutomationTrack, std::less<>> tracks_;
};

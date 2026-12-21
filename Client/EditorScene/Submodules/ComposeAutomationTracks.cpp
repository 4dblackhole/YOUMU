#include "ComposeAutomationTracks.h"

const ComposeAutomationTrack &ComposeAutomationTracks::Track(const IEditorDocument &document,
                                                             const EditorDocumentKey key, const EffectCommandType type,
                                                             const std::string_view target, const bool anyTarget)
{
    if (key_ != key)
    {
        tracks_.clear();
        key_ = key;
    }
    const std::string_view lane = anyTarget ? std::string_view{} : target;
    if (const auto found = tracks_.find(std::tuple{type, anyTarget, lane}); found != tracks_.end())
        return found->second;
    return tracks_.try_emplace(Lane{type, anyTarget, std::string(lane)}, BuildAutomationTrack(document, type, lane, anyTarget))
        .first->second;
}

#pragma once
#include "App/SkinSetSelection.h"
#include "Editing/IEditorDocument.h"
#include "Modes/IEditorAudioSource.h"
#include "Modes/IEditorContext.h"
#include <map>

// Playback-only cues. Clicks never enter the hit-sound FFT analysis source.
class EditorMetronome final
{
  public:
    struct Beat
    {
        double seconds{};
        bool accent{};
    };
    void SetEnabled(bool enabled) noexcept
    {
        enabled_ = enabled;
    }
    bool Enabled() const noexcept
    {
        return enabled_;
    }
    // skin: where the click sounds come from.
    // key: which document and edit the beat grid is compiled from (EditorWorkspace::DocumentKey).
    // Why the beats cannot be placed (a measure line off the clock); nothing is published then.
    [[nodiscard]] std::optional<EditError> Prepare(const SkinSetSelection &skin, const IEditorDocument &,
                                                   EditorDocumentKey key, double endSeconds,
                                                   const std::map<std::string, std::filesystem::path> &,
                                                   std::uint64_t filesRevision, const std::vector<AudioMarker> &);
    const auto &Files() const noexcept
    {
        return files_;
    }
    const auto &Cues() const noexcept
    {
        return cues_;
    }
    const auto &Beats() const noexcept
    {
        return beats_;
    }
    std::uint64_t CueRevision() const noexcept
    {
        return cueRevision_;
    }

  private:
    bool enabled_{}, preparedEnabled_{};
    std::optional<EditorDocumentKey> document_;
    std::uint64_t cueRevision_{};
    std::optional<std::uint64_t> filesRevision_;
    double endSeconds_{};
    std::map<std::string, std::filesystem::path> files_;
    std::vector<AudioMarker> cues_;
    std::vector<Beat> beats_;
};

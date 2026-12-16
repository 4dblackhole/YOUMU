#include "EditorMetronome.h"
#include "App/AssetPaths.h"
#include "EditorTime.h"
#include "Timing/MetronomeBeats.h"
#include <algorithm>

namespace
{
    constexpr const char *BeatId = "Editor.Metronome.Beat";
    constexpr const char *AccentId = "Editor.Metronome.Accent";
    std::variant<std::vector<EditorMetronome::Beat>, EditError> CompileBeats(const MusicalTimeline &timeline,
                                                                             double endSeconds)
    {
        const auto end = Microseconds(endSeconds * 1000);
        auto last = MeasureNearTime(timeline, endSeconds * 1000);
        if (auto *const refused = std::get_if<EditError>(&last))
            return std::move(*refused);
        std::vector<EditorMetronome::Beat> beats;
        for (const auto &beat : CompileQuarterBeats(timeline, std::get<std::int64_t>(last), end))
            beats.push_back({beat.time.count() / 1'000'000.0, beat.accent});
        return beats;
    }
} // namespace

std::optional<EditError> EditorMetronome::Prepare(const SkinSetSelection &skin, const IEditorDocument &document,
                                                  const EditorDocumentKey key, double endSeconds,
                                                  const std::map<std::string, std::filesystem::path> &files,
                                                  std::uint64_t filesRevision, const std::vector<AudioMarker> &markers)
{
    if (filesRevision_ != filesRevision)
    {
        auto prepared = files;
        prepared[BeatId] = EditorSound(skin, L"MetronomeBeat.wav");
        prepared[AccentId] = EditorSound(skin, L"MetronomeAccent.wav");
        files_ = std::move(prepared);
        filesRevision_ = filesRevision;
    }
    const bool gridChanged =
        document_ != key || endSeconds_ != endSeconds;
    if (!gridChanged && preparedEnabled_ == enabled_)
        return std::nullopt;
    // Publish complete caches only after compilation succeeds. No tempo integration per frame.
    auto beats = beats_;
    if (gridChanged)
    {
        auto compiled = CompileBeats(document.Timeline(), endSeconds);
        if (auto *const refused = std::get_if<EditError>(&compiled))
            return std::move(*refused);
        beats = std::get<std::vector<Beat>>(std::move(compiled));
    }
    auto cues = markers;
    if (enabled_)
        for (const auto &beat : beats)
            cues.push_back({beat.seconds, beat.accent ? AccentId : BeatId});
    std::ranges::stable_sort(cues, {}, &AudioMarker::seconds);
    beats_ = std::move(beats);
    cues_ = std::move(cues);
    document_ = key;
    endSeconds_ = endSeconds;
    preparedEnabled_ = enabled_;
    ++cueRevision_;
    return std::nullopt;
}

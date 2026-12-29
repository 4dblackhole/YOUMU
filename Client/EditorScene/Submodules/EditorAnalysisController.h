#pragma once
#include "PhantomCore.h"

#include "Audio/EditorAudioAnalysis.h"
#include "EditorSpectrumCache.h"
#include "GameFlow/GameplayLaunchRequest.h"
#include "Modes/IEditorAudioSource.h"
#include "Modes/IEditorContext.h"
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
// One file analysed as the editor does it: the engine decodes it, and the length the file states reserves the
// retained PCM ahead.
[[nodiscard]] std::variant<AudioAnalysis, std::string> AnalyzeAudioFile(const std::filesystem::path &path,
                                                                       std::stop_token stop);
struct AnalysisBatch
{
    std::map<std::string, AudioAnalysis> sounds;
    // Each sound ID that did not analyse, with why, in ID order.
    std::vector<std::pair<std::string, EditorMessage>> errors;
};
// What a poll of the analysis changed: whether the view must rebuild, and a failure to show in the status line.
struct EditorAnalysisPoll
{
    bool changed{};
    std::optional<EditorMessage> error;
};
struct EditorAnalysisJob;
struct EditorSpectrumJob;
// One worker thread for editor audio analysis and spectrum tiles. The game client (YOUMUGame) owns one for the
// process as a value member and lends it to each editor; leaving the editor never joins it. Jobs own only copied
// paths and result state. Destruction stops the thread after the work it is running.
class AudioAnalysisWorker final
{
  public:
    AudioAnalysisWorker();
    ~AudioAnalysisWorker();
    AudioAnalysisWorker(const AudioAnalysisWorker &) = delete;
    AudioAnalysisWorker &operator=(const AudioAnalysisWorker &) = delete;
    void Enqueue(std::function<void()> operation);

  private:
    struct State;
    std::unique_ptr<State> state_;

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

class EditorAnalysisController final
{
  public:
    EditorAnalysisController() = default;
    // Analysis runs only after this. The worker outlives the editor (the game client owns it).
    void UseWorker(AudioAnalysisWorker &worker) noexcept
    {
        worker_ = PhantomCore::Borrowed<AudioAnalysisWorker>(worker);
    }
    EditorAnalysisController(const EditorAnalysisController &) = delete;
    EditorAnalysisController &operator=(const EditorAnalysisController &) = delete;
    EditorAnalysisController(EditorAnalysisController &&) = delete;
    EditorAnalysisController &operator=(EditorAnalysisController &&) = delete;
    ~EditorAnalysisController()
    {
        Stop();
    }
    void Invalidate() noexcept
    {
        analysisDirty = true;
    }
    void Stop() noexcept;
    // Starts analysis when the mode's files changed and takes a finished result.
    [[nodiscard]] EditorAnalysisPoll Update(const IEditorDocument &, const IEditorAudioSource &,
                                            const SkinSetSelection &skin, const GameplayLaunchRequest &);
    // Starts the missing tiles and cancels work nobody asks for any more. Finished tiles are kept
    // across zoom and seek until the analysed files or, for expected hits, the chart change.
    void PrepareSpectrumTiles(std::span<const EditorSpectrumRequest> requests);
    // The finished tile, marked as recently shown; empty while it is still being analysed.
    std::shared_ptr<const SpectrumTile> Spectrum(const EditorSpectrumRequest &);
    [[nodiscard]] EditorAnalysisPoll PollSpectrum();
    // Cancels unfinished tile work; finished tiles stay available.
    void StopSpectrum() noexcept;
    bool SpectrumRunning() const noexcept;
    // key: which document and edit the markers come from (EditorWorkspace::DocumentKey). The workspace keeps one mode
    // for its whole life, so the key alone says whether the markers are current.
    // Returns the mode's marker error and keeps the previous markers and key when there is one.
    [[nodiscard]] std::optional<EditorMessage> CacheAudioMarkers(const IEditorDocument &, EditorDocumentKey key,
                                                                 const IEditorAudioSource &);
    const AnalysisBatch &Data() const noexcept
    {
        static const AnalysisBatch empty;
        return analysis_ ? *analysis_ : empty;
    }
    const std::vector<AudioMarker> &Markers() const noexcept
    {
        return audioMarkers;
    }
    const std::map<std::string, std::filesystem::path> &Files() const noexcept { return analysisFiles; }
    std::uint64_t FilesRevision() const noexcept { return filesRevision_; }
    [[nodiscard]] std::optional<double> MusicDurationSeconds() const;
    // The analysis of the current files finished without the Music file (it did not open or decode).
    [[nodiscard]] bool MusicUnreadable() const;
    bool Running() const noexcept
    {
        return job_ != nullptr;
    }
    std::uint64_t Revision() const noexcept { return analysisRevision_; }
    // No markers, from no document: the next CacheAudioMarkers asks the mode again.
    void ClearMarkers() noexcept
    {
        audioMarkers.clear();
        audioMarkerDocument_.reset();
    }

  private:
    PhantomCore::Borrowed<AudioAnalysisWorker> worker_;
    void ClearSpectrum() noexcept;
    void RefreshSpectrumSources();
    void StartSpectrumJob(const EditorSpectrumRequest &);
    bool StoreFinishedTiles();
    // Unfinished and failed tile work; a finished tile moves to spectrumTiles_.
    // Each job is shared with its worker task, which may still run after the editor dropped it (cancelled).
    std::map<EditorSpectrumRequest, std::shared_ptr<EditorSpectrumJob>> spectrumJobs_;
    EditorSpectrumCache spectrumTiles_;
    // A copy of audioMarkers shared with the expected-hit tile tasks that read it on the worker thread.
    std::shared_ptr<const std::vector<AudioMarker>> spectrumMarkers_;
    std::uint64_t spectrumAnalysisRevision_{};
    // The markers the expected-hit tiles were analysed with (none: no document, or cleared markers).
    std::optional<EditorDocumentKey> spectrumDocument_;
    bool analysisDirty{true};
    // Shared with its worker task, which may still run after a newer analysis or Stop dropped it (cancelled).
    std::shared_ptr<EditorAnalysisJob> job_;
    // Shared with the spectrum tile tasks reading its PCM on the worker; it is let go there (RetireAnalysis), so the
    // editor thread never frees a decoded song.
    std::shared_ptr<const AnalysisBatch> analysis_;
    std::uint64_t analysisRevision_{};
    std::uint64_t filesRevision_{};
    std::uint64_t analyzedFilesRevision_{};
    std::map<std::string, std::filesystem::path> analysisFiles;
    std::vector<AudioMarker> audioMarkers;
    std::optional<EditorDocumentKey> audioMarkerDocument_;
};

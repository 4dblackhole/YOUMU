#include "EditorAnalysisController.h"
#include "PhantomCore.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>

using namespace PhantomCore;

struct EditorAnalysisJob
{
    std::stop_source cancellation;
    std::atomic<bool> ready{};
    // Becomes the controller's shared analysis_ (see there); the worker writes it before it publishes `ready`.
    std::shared_ptr<const AnalysisBatch> result;
    std::optional<EditorMessage> failure;
};

// The worker thread and its queue. The thread borrows this state, which AudioAnalysisWorker keeps behind a
// unique_ptr until it is joined.
struct AudioAnalysisWorker::State
{
    void Run(std::stop_token stop)
    {
        while (!stop.stop_requested())
        {
            std::function<void()> operation;
            if (!WaitAndDequeue(stop, operation))
                break;
            // Queue access has finished and its lock has left scope before
            // running work, including destruction of retired audio data.
            try { operation(); }
            catch (...) { /* style-allow(catch): a task that fails (memory) must not end the worker thread. */ }
        }
    }
    bool WaitAndDequeue(std::stop_token stop, std::function<void()> &operation)
    {
        std::unique_lock lock(mutex);
        if (!wake.wait(lock, stop, [this] { return !operations.empty(); }))
            return false;
        operation = std::move(operations.front());
        operations.pop_front();
        return true;
    }
    std::mutex mutex;
    std::condition_variable_any wake;
    std::deque<std::function<void()>> operations;
    // Last, so the thread stops and joins before the queue it reads is destroyed.
    std::jthread thread;
};

AudioAnalysisWorker::AudioAnalysisWorker() : state_(std::make_unique<State>())
{
    state_->thread = std::jthread([state = state_.get()](std::stop_token stop) { state->Run(stop); });
}

AudioAnalysisWorker::~AudioAnalysisWorker()
{
    static_cast<void>(state_->thread.request_stop());
    state_->wake.notify_all();
    if (state_->thread.joinable())
        state_->thread.join();
}

void AudioAnalysisWorker::Enqueue(std::function<void()> operation)
{
    {
        const std::scoped_lock lock(state_->mutex);
        state_->operations.push_back(std::move(operation));
    }
    state_->wake.notify_one();
}

struct EditorSpectrumJob
{
    std::stop_source cancellation;
    std::atomic<bool> ready{};
    // Moves into the tile cache, which shares tiles with the Audio tab; written before `ready` is published.
    std::shared_ptr<const SpectrumTile> result;
    std::optional<EditorMessage> failure;
    bool reported{}; // a failure already shown; only read/written by the editor thread
};

namespace
{
    constexpr std::size_t MusicTrack = 0, TrackCount = 2;
    constexpr std::string_view AnalysisFailed = "Editor.errors.analysisFailed";

    // The status line's list of sounds that did not analyse ("<id>: <why>; " each), or none when all did.
    std::optional<EditorMessage> SoundFailures(const std::vector<std::pair<std::string, EditorMessage>> &failures)
    {
        if (failures.empty())
            return std::nullopt;
        auto rest = EditorMessage::Literal({});
        for (auto failure = failures.rbegin(); failure != failures.rend(); ++failure)
            rest = EditorMessage::Keyed("Editor.errors.soundFailed",
                                        {EditorMessage::Literal(failure->first), failure->second, std::move(rest)});
        return rest;
    }

    // Runs worker work and returns why it failed. Expected failures already come back as values (a source that does not
    // open or decode or that analysis refuses, a cancelled pass); what reaches here is a real error, such as memory.
    // The editor shows the reason in its status line.
    template <typename Work> std::optional<EditorMessage> WorkFailure(Work &&work, const std::string_view unnamed)
    {
        try
        {
            work();
            return std::nullopt;
        }
        catch (const std::exception &error) // style-allow(catch): a real error on the worker becomes the status reason.
        {
            return EditorMessage::Literal(error.what());
        }
        catch (...) // style-allow(catch): an error with no message still ends this work, not the worker.
        {
            return EditorMessage::Keyed(unnamed);
        }
    }

    // The length the file states, read without decoding it; 0 when it states none (a codec that is only read whole, or
    // a file that does not open, whose reason the analysis then gives).
    std::uint64_t StatedFrames(const std::filesystem::path &path, const std::stop_token stop)
    {
        const auto opened = OpenSeekablePcm(path, stop);
        const auto *const reader = std::get_if<std::unique_ptr<ISeekablePcm>>(&opened);
        if (reader == nullptr || *reader == nullptr)
            return 0;
        return (*reader)->Format().frames;
    }

    // Borrows the job: the worker task that calls it holds the job's shared ownership.
    void AnalyzeFiles(EditorAnalysisJob &job,
                      const std::map<std::string, std::filesystem::path> &files)
    {
        const auto stop = job.cancellation.get_token();
        if (stop.stop_requested())
            return;
        auto result = std::make_shared<AnalysisBatch>();
        for (const auto &[id, path] : files)
        {
            if (stop.stop_requested())
                return;
            std::optional<EditorMessage> unanalysed;
            const auto failure = WorkFailure(
                [&]
                {
                    auto analyzed = AnalyzeAudioFile(path, stop);
                    if (std::string *const refused = std::get_if<std::string>(&analyzed))
                        unanalysed = EditorMessage::Literal(std::move(*refused));
                    else
                        result->sounds.emplace(id, std::get<AudioAnalysis>(std::move(analyzed)));
                },
                AnalysisFailed);
            if (failure)
                unanalysed = failure;
            if (unanalysed)
                result->errors.emplace_back(id, std::move(*unanalysed));
        }
        job.result = std::move(result);
        job.ready.store(true, std::memory_order_release);
    }

    // The music track, or every expected hit's sound at its marker, accumulated into one tile.
    std::shared_ptr<SpectrumTile> DrawSpectrumTile(const EditorSpectrumRequest &request, const AnalysisBatch &data,
                                                   const std::shared_ptr<const std::vector<AudioMarker>> &markers,
                                                   const std::stop_token stop)
    {
        auto result = std::make_shared<SpectrumTile>();
        result->columns = request.region.columns;
        result->bands = request.region.bands;
        result->levels.resize(result->columns * result->bands);
        const auto accumulate = [&](const AudioAnalysis &sound, const std::span<const double> offsets) {
            if (sound.pcm) AccumulateAudioSpectrum(*result, *sound.pcm, request.region, offsets, stop);
        };
        if (request.track == MusicTrack)
        {
            constexpr double MusicOffset = 0;
            if (const auto music = data.sounds.find("Music"); music != data.sounds.end())
                accumulate(music->second, {&MusicOffset, 1});
            return result;
        }
        double longest = 0;
        for (const auto &[id, sound] : data.sounds)
            if (id != "Music") longest = std::max(longest, sound.durationSeconds);
        // Each sound's offsets in the tile, so that one sound's spectra are analysed once for all its markers.
        std::map<std::string_view, std::vector<double>> offsets;
        for (auto marker = std::ranges::lower_bound(*markers, request.region.begin - longest, {}, &AudioMarker::seconds);
             marker != markers->end() && marker->seconds < request.region.begin + request.region.seconds; ++marker)
            offsets[marker->sound].push_back(marker->seconds);
        for (const auto &[id, at] : offsets)
        {
            if (stop.stop_requested())
                break;
            if (const auto sound = data.sounds.find(std::string(id)); sound != data.sounds.end())
                accumulate(sound->second, at);
        }
        return result;
    }

    // Audio data is released on the worker, so the editor thread never frees a whole decoded song.
    void RetireAnalysis(AudioAnalysisWorker *const worker, std::shared_ptr<const AnalysisBatch> result) noexcept
    {
        if (!result || worker == nullptr)
            return;
        // No memory to queue the release ends the process (noexcept: std::terminate, then the crash dump).
        worker->Enqueue([result = std::move(result)] {});
    }
} // namespace

std::variant<AudioAnalysis, std::string> AnalyzeAudioFile(const std::filesystem::path &path, const std::stop_token stop)
{
    return AnalyzeAudio(path, stop, TryDecodeAudioPcm, StatedFrames(path, stop));
}

void EditorAnalysisController::Stop() noexcept
{
    ClearSpectrum();
    if (job_)
    {
        job_->cancellation.request_stop();
        if (job_->ready.load(std::memory_order_acquire))
            RetireAnalysis(worker_.Get(), std::move(job_->result));
        job_.reset();
    }
    RetireAnalysis(worker_.Get(), std::move(analysis_));
    analysisFiles.clear();
    ++filesRevision_;
    analysisDirty = true;
    ++analysisRevision_;
}

EditorAnalysisPoll EditorAnalysisController::Update(const IEditorDocument &document, const IEditorAudioSource &mode,
                                                    const SkinSetSelection &skin, const GameplayLaunchRequest &request)
{
    // Without a worker (a workspace that never got one) nothing is analysed.
    if (worker_ == nullptr)
        return {};
    if (analysisDirty)
    {
        analysisDirty = false;
        auto listed = mode.AudioFiles(document, request, skin);
        if (listed.error)
            return {false, std::move(listed.error)};
        auto files = std::move(listed.files);
        if (files != analysisFiles)
        {
            ClearSpectrum();
            if (job_)
            {
                job_->cancellation.request_stop();
                if (job_->ready.load(std::memory_order_acquire))
                    RetireAnalysis(worker_.Get(), std::move(job_->result));
            }
            auto next = std::make_shared<EditorAnalysisJob>();
            worker_->Enqueue([next, files] {
                BackgroundWork work("analyze editor sounds");
                if (auto failure = WorkFailure([&] { AnalyzeFiles(*next, files); }, AnalysisFailed))
                {
                    work.Failed();
                    next->failure = std::move(failure);
                    next->ready.store(true, std::memory_order_release);
                }
                // A cancelled analysis returns without a result.
                else if (!next->ready.load(std::memory_order_acquire))
                    work.Cancelled();
            });
            job_ = std::move(next);
            analysisFiles = std::move(files);
            ++filesRevision_;
        }
    }
    if (!job_ || !job_->ready.load(std::memory_order_acquire))
        return {};
    if (job_->failure)
    {
        EditorAnalysisPoll failed{true, std::move(*job_->failure)};
        job_.reset();
        return failed;
    }
    ClearSpectrum();
    RetireAnalysis(worker_.Get(), std::move(analysis_));
    analysis_ = std::move(job_->result);
    analyzedFilesRevision_ = filesRevision_;
    ++analysisRevision_;
    job_.reset();
    return {true, SoundFailures(analysis_->errors)};
}

std::optional<double> EditorAnalysisController::MusicDurationSeconds() const
{
    // Old FFT data may stay visible while a new source is analyzed, but it
    // must never supply a seek destination for the replacement music file.
    if (analysisDirty || job_)
        return std::nullopt;
    if (!analysis_ || analyzedFilesRevision_ != filesRevision_)
        return std::nullopt;
    const auto music = analysis_->sounds.find("Music");
    return music == analysis_->sounds.end() ? std::nullopt : std::optional{music->second.durationSeconds};
}

bool EditorAnalysisController::MusicUnreadable() const
{
    if (analysisDirty || job_)
        return false;
    if (!analysis_ || analyzedFilesRevision_ != filesRevision_)
        return false;
    return analysisFiles.contains("Music") && !analysis_->sounds.contains("Music");
}

std::optional<EditorMessage> EditorAnalysisController::CacheAudioMarkers(const IEditorDocument &document,
                                                                         const EditorDocumentKey key,
                                                                         const IEditorAudioSource &mode)
{
    if (audioMarkerDocument_ == key)
        return std::nullopt;
    auto markers = mode.AudioMarkers(document);
    if (markers.error)
        return std::move(markers.error);
    audioMarkers = std::move(markers.markers);
    audioMarkerDocument_ = key;
    return std::nullopt;
}

void EditorAnalysisController::StopSpectrum() noexcept
{
    for (auto &[request, job] : spectrumJobs_) job->cancellation.request_stop();
    spectrumJobs_.clear();
}

void EditorAnalysisController::ClearSpectrum() noexcept
{
    StopSpectrum();
    spectrumTiles_.Clear();
    spectrumMarkers_.reset();
    spectrumDocument_.reset();
}

// Tiles belong to one analysis result; expected-hit tiles also to one set of chart markers.
void EditorAnalysisController::RefreshSpectrumSources()
{
    if (spectrumAnalysisRevision_ != analysisRevision_)
    {
        ClearSpectrum();
        spectrumAnalysisRevision_ = analysisRevision_;
    }
    const bool markersChanged = spectrumDocument_ != audioMarkerDocument_;
    if (!markersChanged && spectrumMarkers_) return;
    // The music does not depend on the chart: only the expected hits are analysed again.
    for (auto it = spectrumJobs_.begin(); it != spectrumJobs_.end();)
        if (it->first.track != MusicTrack)
        {
            it->second->cancellation.request_stop();
            it = spectrumJobs_.erase(it);
        }
        else ++it;
    for (std::size_t track = MusicTrack + 1; track < TrackCount; ++track) spectrumTiles_.ClearTrack(track);
    spectrumDocument_ = audioMarkerDocument_;
    spectrumMarkers_ = std::make_shared<const std::vector<AudioMarker>>(audioMarkers);
}

void EditorAnalysisController::StartSpectrumJob(const EditorSpectrumRequest &request)
{
    if (worker_ == nullptr)
        return;
    auto job = std::make_shared<EditorSpectrumJob>();
    worker_->Enqueue([job, request, data = analysis_, markers = spectrumMarkers_] {
        const auto stop = job->cancellation.get_token();
        if (stop.stop_requested()) return;
        BackgroundWork work("draw editor spectrum");
        std::shared_ptr<SpectrumTile> result;
        if (auto failure = WorkFailure([&] { result = DrawSpectrumTile(request, *data, markers, stop); },
                                       "Editor.errors.detailedAnalysisFailed"))
        {
            work.Failed();
            job->failure = std::move(failure);
        }
        else if (stop.stop_requested())
        {
            work.Cancelled();
            return;
        }
        else
            job->result = std::move(result);
        job->ready.store(true, std::memory_order_release);
    });
    spectrumJobs_.emplace(request, std::move(job));
}

void EditorAnalysisController::PrepareSpectrumTiles(std::span<const EditorSpectrumRequest> requests)
{
    if (!analysis_) return;
    RefreshSpectrumSources();
    // Keep what has finished, then cancel obsolete work before enqueueing new zoom/seek/frequency requests.
    static_cast<void>(StoreFinishedTiles());
    for (auto it = spectrumJobs_.begin(); it != spectrumJobs_.end();)
        if (std::ranges::find(requests, it->first) == requests.end())
        {
            it->second->cancellation.request_stop();
            it = spectrumJobs_.erase(it);
        }
        else ++it;
    for (const auto &request : requests)
    {
        if (spectrumTiles_.Contains(request) || spectrumJobs_.contains(request)) continue;
        StartSpectrumJob(request);
    }
}

std::shared_ptr<const SpectrumTile> EditorAnalysisController::Spectrum(const EditorSpectrumRequest &request)
{
    return spectrumTiles_.Find(request);
}

// Moves every finished tile from its job into the cache. A failed job stays listed, so the same
// request is not started again every frame.
bool EditorAnalysisController::StoreFinishedTiles()
{
    bool stored = false;
    for (auto it = spectrumJobs_.begin(); it != spectrumJobs_.end();)
    {
        auto &job = *it->second;
        // The worker writes the result or failure before it publishes `ready`.
        const bool finished = job.ready.load(std::memory_order_acquire);
        if (!finished || job.failure)
        {
            ++it;
            continue;
        }
        spectrumTiles_.Store(it->first, std::move(job.result));
        it = spectrumJobs_.erase(it);
        stored = true;
    }
    return stored;
}

EditorAnalysisPoll EditorAnalysisController::PollSpectrum()
{
    EditorAnalysisPoll poll{StoreFinishedTiles(), {}};
    for (auto &[request, job] : spectrumJobs_)
    {
        const bool finished = job->ready.load(std::memory_order_acquire);
        if (!finished || job->reported) continue;
        // A tile that finished after the pass above is stored by the next poll; show each failure once.
        if (!job->failure) continue;
        job->reported = poll.changed = true;
        poll.error = *job->failure;
    }
    return poll;
}

bool EditorAnalysisController::SpectrumRunning() const noexcept
{
    return std::ranges::any_of(spectrumJobs_, [](const auto &entry) {
        return !entry.second->ready.load(std::memory_order_acquire);
    });
}

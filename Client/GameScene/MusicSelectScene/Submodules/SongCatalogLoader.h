#pragma once
#include "App/GameDataPaths.h"
#include "Catalog/SongCatalog.h"
#include "Catalog/SongsFolderStamp.h"
#include "GameFlow/ChartLoadJob.h"
#include "GameLog/GameLog.h"
#include "Mode/PlayGameModeFactory.h"
#include "PhantomCore.h"
#include "Records/LocalOffsetStore.h"
#include "Records/PlayRecordStore.h"
#include <atomic>
#include <cwctype>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

// KeepAlive retains copied-data jobs across play/editor transitions. A new root
// cancels the old generation; only the current generation can publish progress.
class SongCatalogLoader final
{
public:
    // The player's files that each finished scan brings up to the chart versions it read: the play records (DATA-01.15)
    // and the local offsets (TIME-01.9).
    struct ChartFiles
    {
        std::filesystem::path records;
        std::filesystem::path localOffsets;
    };
    // The workers belong to the game client, which outlives every song library. Without files a scan leaves them alone.
    SongCatalogLoader(ChartLoadWorkers& workers, std::optional<ChartFiles> files)
        : workers_(workers), files_(std::move(files)) {}
    bool Refresh(const std::filesystem::path& root)
    {
        if (job_.Busy() && loadingRoot_ == root) return false;
        if (loadingRoot_ != root)
        {
            job_.Cancel();
            cache_.reset();
        }
        if (!cache_)
            cache_ = std::make_shared<SongCatalog>(
                SongCatalog::MetadataIndex(CachePath(root), CountPlayableNotes));
        loadingRoot_ = root;
        progress_ = std::make_shared<Progress>();
        const auto cache = cache_;
        const auto progress = progress_;
        job_ = StartChartLoad(workers_, [cache, progress, root, files = files_](std::stop_token stop)
        {
            PhantomCore::BackgroundWork work("read song list");
            // The folder as this scan begins reading it; a later check compares with it.
            auto stamp = SongsFolderStamp::Take(root);
            {
                const std::scoped_lock lock(progress->mutex);
                progress->stamp = std::move(stamp);
            }
            auto result = cache->Load(root, stop, [progress, stop](SongCatalogEntry entry)
            {
                // After a stop nothing more is published; the scan returns a cancelled result at its next stage.
                if (ChartLoadStopped(stop))
                    return;
                {
                    const std::scoped_lock lock(progress->mutex);
                    progress->entries.push_back(std::move(entry));
                }
                progress->pending.store(true, std::memory_order_release);
            });
            if (result.cancelled)
                work.Cancelled();
            else if (files)
                FollowCharts(*files, result);
            return result;
        });
        return true;
    }
    // Starts listing root on a worker (SongsFolderStamp), unless a listing is already running; PollCheck gives it.
    void StartCheck(const std::filesystem::path& root)
    {
        if (checkJob_.Busy()) return;
        checkJob_ = StartChartLoad(workers_, [root](std::stop_token)
        {
            PhantomCore::BackgroundWork work("check song folders");
            return SongsFolderStamp::Take(root);
        });
    }
    [[nodiscard]] std::optional<SongsFolderStamp> PollCheck() { return checkJob_.Poll(); }
    [[nodiscard]] bool Checking() const noexcept { return checkJob_.Busy(); }
    [[nodiscard]] bool Scanning() const noexcept { return job_.Busy(); }
    // The folder as the scan that Poll just gave began reading it; none when that scan failed before listing it.
    [[nodiscard]] std::optional<SongsFolderStamp> TakeScanStamp()
    {
        if (!progress_) return {};
        const std::scoped_lock lock(progress_->mutex);
        return std::exchange(progress_->stamp, std::nullopt);
    }
    void Cancel() noexcept
    {
        checkJob_.Cancel();
        job_.Cancel();
        cache_.reset();
        progress_.reset();
        loadingRoot_.clear();
    }
    std::vector<SongCatalogEntry> PollProgress()
    {
        if (!progress_ || !progress_->pending.exchange(false, std::memory_order_acq_rel))
            return {};
        std::vector<SongCatalogEntry> entries;
        const std::scoped_lock lock(progress_->mutex);
        entries.swap(progress_->entries);
        return entries;
    }
    std::optional<SongCatalogLoadResult> Poll()
    {
        // The scan reports a folder or file it cannot read in its diagnostics and does not throw.
        auto result = job_.Poll();
        // A cancelled scan is not a catalog; it is dropped like one that has not finished.
        if (result && result->cancelled)
            return {};
        return result;
    }

private:
    // The records and local offsets follow the charts as the scan read them, before the list is shown: a changed
    // pattern's old records are hidden or deleted, and a moved chart keeps its own. A pattern whose files could not be
    // hashed is left as it is.
    static void FollowCharts(const ChartFiles &files, const SongCatalogLoadResult &result)
    {
        std::vector<ChartSighting> sightings;
        for (const auto &song : result.songs)
            for (const auto &pattern : song.patterns)
                if (auto version = ChartVersionOf(pattern))
                    sightings.push_back({pattern.patternPath, std::move(*version)});
        if (auto problem = PlayRecordStore(files.records).UpdateChartVersions(sightings))
            game_log::Write("record versions: " + *problem);
        if (auto problem = LocalOffsetStore(files.localOffsets).See(sightings))
            game_log::Write("local offsets: " + *problem);
    }
    struct Progress
    {
        std::atomic<bool> pending{};
        std::mutex mutex;
        std::vector<SongCatalogEntry> entries;
        std::optional<SongsFolderStamp> stamp; // Set when the scan begins.
    };
    // The index file of a Songs root; none (an index in memory only) without a user cache directory.
    static std::optional<std::filesystem::path> CachePath(const std::filesystem::path &root)
    {
        const auto directory = GameCacheDirectory();
        if (!directory)
            return std::nullopt;
        std::uint64_t hash = 14695981039346656037ULL;
        for (const auto character : root.lexically_normal().generic_wstring())
            hash = (hash ^ static_cast<std::uint64_t>(std::towlower(character))) * 1099511628211ULL;
        return *directory / L"SongCatalog" / (std::to_string(hash) + ".bin");
    }
    ChartLoadWorkers& workers_;
    std::optional<ChartFiles> files_;
    // Shared with the job: Cancel does not wait for the worker, so a cancelled generation keeps its own
    // until it finishes there.
    std::shared_ptr<SongCatalog> cache_;
    std::shared_ptr<Progress> progress_; // Shared the same way; the job publishes scanned songs into it.
    ChartLoadJob<SongCatalogLoadResult> job_;
    // A listing of the Songs folder to compare with the last scan's (SongLibrary::CheckSongsFolder).
    ChartLoadJob<SongsFolderStamp> checkJob_;
    std::filesystem::path loadingRoot_;
};

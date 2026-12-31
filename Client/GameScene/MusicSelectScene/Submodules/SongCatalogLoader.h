#pragma once
#include "App/GameDataPaths.h"
#include "Catalog/OsuCatalog.h"
#include "Catalog/OsuChartFile.h"
#include "Catalog/SongCatalog.h"
#include "Catalog/SongsFolderStamp.h"
#include "GameFlow/ChartLoadJob.h"
#include "GameFlow/OsuListReader.h"
#include "GameLog/GameLog.h"
#include "Mode/PlayGameModeFactory.h"
#include "PhantomCore.h"
#include "Records/LocalOffsetStore.h"
#include "Records/PlayRecordStore.h"
#include <algorithm>
#include <atomic>
#include <cwctype>
#include <map>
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
    // Which songs a scan lists.
    enum class Songs : std::uint8_t
    {
        Youmu,
        YoumuAndOsu, // The .osu charts of the folders too (OsuCatalog).
    };
    // The workers belong to the game client, which outlives every song library. Without files a scan leaves them alone.
    SongCatalogLoader(ChartLoadWorkers& workers, std::optional<ChartFiles> files, const Songs songs = Songs::Youmu)
        : workers_(workers), files_(std::move(files)), songs_(songs) {}
    // The Songs folders as one listing: each folder's stamp, in the folders' order by path.
    using FolderStamps = std::vector<SongsFolderStamp>;
    // Scans the folders one after another on one worker, so the other stays free for a play; the first ones are listed
    // first. False when the same folders (in any order) are being scanned already.
    bool Refresh(std::vector<std::filesystem::path> roots)
    {
        const auto set = Sorted(roots);
        if (job_.Busy() && set == loadingRoots_) return false;
        // A cancelled scan may still read its caches on the worker, so the next one starts from the disk indexes.
        if (job_.Busy())
            caches_.clear();
        job_.Cancel();
        std::erase_if(caches_, [&set](const auto& cache) { return !std::ranges::binary_search(set, cache.first); });
        std::vector<Folder> folders;
        for (auto& root : roots)
        {
            auto& catalogs = caches_[root];
            if (catalogs.empty())
                catalogs = CatalogsOf(root);
            folders.push_back({std::move(root), catalogs});
        }
        loadingRoots_ = set;
        progress_ = std::make_shared<Progress>();
        const auto progress = progress_;
        job_ = StartChartLoad(workers_, [folders = std::move(folders), set, progress, files = files_](std::stop_token stop)
        {
            PhantomCore::BackgroundWork work("read song list");
            // The folders as this scan begins reading them; a later check compares with them.
            auto stamps = TakeStamps(set);
            {
                const std::scoped_lock lock(progress->mutex);
                progress->stamps = std::move(stamps);
            }
            std::vector<SongCatalogLoadResult> read;
            const auto publish = [progress, stop](SongCatalogEntry entry)
            {
                // After a stop nothing more is published; the scan returns a cancelled result at its next stage.
                if (ChartLoadStopped(stop))
                    return;
                {
                    const std::scoped_lock lock(progress->mutex);
                    progress->entries.push_back(std::move(entry));
                }
                progress->pending.store(true, std::memory_order_release);
            };
            for (const auto& folder : folders)
                for (const auto& catalog : folder.catalogs)
                {
                    read.push_back(catalog->Load(folder.root, stop, publish));
                    // One reader is enough to say that the folder is not there.
                    if (!read.back().missingRoots.empty())
                        break;
                }
            auto result = MergeCatalogs(std::move(read));
            LogRefusedOsuCharts(result);
            if (result.cancelled)
                work.Cancelled();
            else if (files)
                FollowCharts(*files, result);
            return result;
        });
        return true;
    }
    // Starts listing the folders on a worker (SongsFolderStamp), unless a listing is already running; PollCheck gives it.
    void StartCheck(const std::vector<std::filesystem::path>& roots)
    {
        if (checkJob_.Busy()) return;
        checkJob_ = StartChartLoad(workers_, [set = Sorted(roots)](std::stop_token)
        {
            PhantomCore::BackgroundWork work("check song folders");
            return TakeStamps(set);
        });
    }
    [[nodiscard]] std::optional<FolderStamps> PollCheck() { return checkJob_.Poll(); }
    [[nodiscard]] bool Checking() const noexcept { return checkJob_.Busy(); }
    [[nodiscard]] bool Scanning() const noexcept { return job_.Busy(); }
    // The folders as the scan that Poll just gave began reading them; none when that scan failed before listing them.
    [[nodiscard]] std::optional<FolderStamps> TakeScanStamps()
    {
        if (!progress_) return {};
        const std::scoped_lock lock(progress_->mutex);
        return std::exchange(progress_->stamps, std::nullopt);
    }
    // The folders by path, each once: what a scan or a listing of the same folders compares.
    [[nodiscard]] static std::vector<std::filesystem::path> Sorted(std::vector<std::filesystem::path> roots)
    {
        std::ranges::sort(roots);
        const auto repeated = std::ranges::unique(roots);
        roots.erase(repeated.begin(), repeated.end());
        return roots;
    }
    void Cancel() noexcept
    {
        checkJob_.Cancel();
        job_.Cancel();
        caches_.clear();
        progress_.reset();
        loadingRoots_.clear();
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
    // The readers of one folder with what their last scans read. They are shared with the job: Cancel does not wait for
    // the worker, so a cancelled scan keeps its own until it finishes there.
    using Catalogs = std::vector<std::shared_ptr<ISongCatalog>>;
    // One folder of a scan.
    struct Folder
    {
        std::filesystem::path root;
        Catalogs catalogs; // Shared with caches_ (see above).
    };
    [[nodiscard]] Catalogs CatalogsOf(const std::filesystem::path& root) const
    {
        Catalogs catalogs{std::make_shared<SongCatalog>(
            SongCatalog::MetadataIndex(CachePath(root, L".bin"), CountPlayableNotes))};
        if (songs_ == Songs::YoumuAndOsu)
            catalogs.push_back(std::make_shared<OsuCatalog>(CachePath(root, L".osu.bin"),
                                                            std::make_unique<OsuListReader>()));
        return catalogs;
    }
    // A chart the game cannot play is not in the list; only the log can say why. The scan that read it names it.
    static void LogRefusedOsuCharts(const SongCatalogLoadResult& result)
    {
        for (const auto& diagnostic : result.diagnostics)
            if (IsOsuChartFile(diagnostic.location.file))
                game_log::Write("osu! chart not listed: " + utf8::PathToUtf8Lossy(diagnostic.location.file) + ":" +
                                std::to_string(diagnostic.location.line) + ": " + diagnostic.message);
    }
    [[nodiscard]] static FolderStamps TakeStamps(const std::vector<std::filesystem::path>& roots)
    {
        FolderStamps stamps;
        stamps.reserve(roots.size());
        for (const auto& root : roots)
            stamps.push_back(SongsFolderStamp::Take(root));
        return stamps;
    }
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
        std::optional<FolderStamps> stamps; // Set when the scan begins.
    };
    // The index file of one reader of a Songs root; none (an index in memory only) without a user cache directory.
    static std::optional<std::filesystem::path> CachePath(const std::filesystem::path &root,
                                                          const std::wstring_view ending)
    {
        const auto directory = GameCacheDirectory();
        if (!directory)
            return std::nullopt;
        std::uint64_t hash = 14695981039346656037ULL;
        for (const auto character : root.lexically_normal().generic_wstring())
            hash = (hash ^ static_cast<std::uint64_t>(std::towlower(character))) * 1099511628211ULL;
        return *directory / L"SongCatalog" / (std::to_wstring(hash) + std::wstring(ending));
    }
    ChartLoadWorkers& workers_; // style-allow(reference-member): ClientLogic: no engine dependency
    std::optional<ChartFiles> files_;
    const Songs songs_;
    // By Songs folder. Shared with the job, as a Folder is: a cancelled scan keeps its own until it finishes there.
    std::map<std::filesystem::path, Catalogs> caches_;
    std::shared_ptr<Progress> progress_; // Shared like a cache; the job publishes scanned songs into it.
    ChartLoadJob<SongCatalogLoadResult> job_;
    // A listing of the Songs folders to compare with the last scan's (SongLibrary::CheckSongsFolder).
    ChartLoadJob<FolderStamps> checkJob_;
    std::vector<std::filesystem::path> loadingRoots_; // Sorted.
};

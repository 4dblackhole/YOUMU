#include "OsuImport.h"
#include "App/FileAccess.h"
#include "App/FolderDialog.h"
#include "Contract/ContractFailure.h"
#include "OsuImportValidation.h"
#include "SongSelectionText.h"
#include "Texts/GameScene/MusicSelectScene/MusicSelectTexts.h"
#include "YOUMUAssets.h"
#include "Utf8/Utf8.h"
#include "Utility/SharedFile.h"
#include <Windows.h>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cwctype>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <stop_token>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace
{
    namespace fs = std::filesystem;
    using PhantomCore::UniqueHandle;
    // The most a converter may write to stdout or stderr.
    constexpr std::uintmax_t CaptureLimit = 16 * 1024 * 1024;
    constexpr int FolderAttempts = 100;
    // The converter's programs, in one folder: .osu to YOUMU's files, and the names of an osu! pack's songs.
    constexpr const wchar_t *ConverterProgram = L"OsuTaikoConverter.exe";
    constexpr const wchar_t *PackNamesProgram = L"OsuPackNames.exe";
    // The converter's exit code for a chart its name list leaves out (a blank chart of a folder of several songs).
    constexpr DWORD LeftOutCode = 7;

    // Why the last Win32 call failed, as the import reports it: the system's text for its error code.
    std::string LastWin32Problem()
    {
        return std::system_category().message(static_cast<int>(GetLastError()));
    }
    std::wstring Quote(std::wstring_view value)
    {
        std::wstring result = L"\"";
        std::size_t slashes{};
        for (const auto c : value)
        {
            if (c == L'\\')
            {
                ++slashes;
                continue;
            }
            result.append(c == L'\"' ? slashes * 2 + 1 : slashes, L'\\');
            slashes = 0;
            result.push_back(c);
        }
        result.append(slashes * 2, L'\\');
        return result + L'\"';
    }
    // The import's private temporary folder for every converter output; removed with its owner. Empty until
    // Create made it.
    class Capture final
    {
      public:
        Capture() = default;
        ~Capture()
        {
            std::error_code ignored;
            if (!path_.empty())
                fs::remove_all(path_, ignored);
        }
        Capture(const Capture &) = delete;
        Capture &operator=(const Capture &) = delete;
        // Why the folder could not be made, or nothing when it was.
        [[nodiscard]] std::optional<std::string> Create()
        {
            std::error_code error;
            const auto parent = fs::temp_directory_path(error);
            if (error)
                return FileSystemProblem(error, parent);
            const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
            for (int retry = 0; retry < FolderAttempts; ++retry)
            {
                auto candidate = parent / (L"YOUMU-osu-" + std::to_wstring(nonce) + L"-" + std::to_wstring(retry));
                if (fs::create_directory(candidate, error))
                {
                    path_ = std::move(candidate);
                    return std::nullopt;
                }
                if (error)
                    return FileSystemProblem(error, candidate);
            }
            return "Cannot create converter output capture.";
        }
        [[nodiscard]] const fs::path &Path() const noexcept
        {
            return path_;
        }

      private:
        fs::path path_;
    };
    // What a converter wrote to stdout or stderr.
    struct CapturedText
    {
        std::string text;
    };
    // The captured text, or why it cannot be read.
    std::variant<CapturedText, std::string> ReadCapture(const fs::path &path)
    {
        std::error_code error;
        const auto size = fs::file_size(path, error);
        if (error)
            return FileSystemProblem(error, path);
        if (size > CaptureLimit)
            return "Converter output exceeds 16 MiB.";
        auto text = ReadWholeFile(path);
        if (!text)
            return "Cannot read converter output.";
        return CapturedText{std::move(*text)};
    }
    // How a converter run ended. A cancelled or timed-out converter was terminated with its Job object.
    struct RunEnd
    {
        enum class Kind
        {
            Exited,
            TimedOut,
            Cancelled,
        };
        Kind kind{Kind::Exited};
        DWORD code{};
    };
    // Makes a Job object kill its processes when its last handle closes, so a converter never outlives this run
    // (or the game, if the game ends first). Why it could not, or nothing.
    std::optional<std::string> KillOnClose(const UniqueHandle &job)
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(job.Get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
            return LastWin32Problem();
        return std::nullopt;
    }
    // What a run does on its worker while its program works, once every wait slice.
    using WhileRunning = std::function<void()>;
    // Waits for the converter in short slices, so Cancel and the time limit act within one slice.
    std::variant<RunEnd, std::string> WaitForConverter(const HANDLE process, const HANDLE job, const std::stop_token stop,
                                                       const WhileRunning &meanwhile)
    {
        constexpr DWORD SliceMilliseconds = 50;
        constexpr DWORD TerminateWaitMilliseconds = 5000;
        const auto deadline = std::chrono::steady_clock::now() + OsuImport::ConverterTimeLimit;
        for (;;)
        {
            const DWORD waited = WaitForSingleObject(process, SliceMilliseconds);
            if (waited == WAIT_OBJECT_0)
                break;
            if (waited != WAIT_TIMEOUT)
                return LastWin32Problem();
            if (meanwhile)
                meanwhile();
            const bool cancelled = stop.stop_requested();
            if (!cancelled && std::chrono::steady_clock::now() < deadline)
                continue;
            TerminateJobObject(job, 1);
            static_cast<void>(WaitForSingleObject(process, TerminateWaitMilliseconds));
            return RunEnd{cancelled ? RunEnd::Kind::Cancelled : RunEnd::Kind::TimedOut, 1};
        }
        DWORD code{};
        if (!GetExitCodeProcess(process, &code))
            return LastWin32Problem();
        return RunEnd{RunEnd::Kind::Exited, code};
    }
    // The converter's standard handles: files of the run's folder for its output and NUL for its input. Each is
    // inheritable and handed to the converter alone.
    struct StandardHandles
    {
        UniqueHandle output, errors, input;
    };
    std::variant<StandardHandles, std::string> OpenStandardHandles(const fs::path &directory)
    {
        SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        const auto written = [&](const wchar_t *name) {
            return UniqueHandle(CreateFileW((directory / name).c_str(), GENERIC_WRITE, FILE_SHARE_READ, &security,
                                            CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        };
        StandardHandles handles;
        handles.output = written(L"stdout");
        if (!handles.output)
            return LastWin32Problem();
        handles.errors = written(L"stderr");
        if (!handles.errors)
            return LastWin32Problem();
        handles.input = UniqueHandle(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security,
                                                 OPEN_EXISTING, 0, nullptr));
        if (!handles.input)
            return LastWin32Problem();
        return handles;
    }
    // A thread attribute list that limits the handles the converter inherits to `inherited`. Deleted with it.
    class InheritedHandles final
    {
      public:
        InheritedHandles() = default;
        ~InheritedHandles()
        {
            if (initialized_)
                DeleteProcThreadAttributeList(List());
        }
        InheritedHandles(const InheritedHandles &) = delete;
        InheritedHandles &operator=(const InheritedHandles &) = delete;
        // Why the list could not be made, or nothing. `inherited` must live until the process is created.
        [[nodiscard]] std::optional<std::string> Limit(std::span<HANDLE> inherited)
        {
            SIZE_T size{};
            InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
            if (!size || GetLastError() != ERROR_INSUFFICIENT_BUFFER)
                return "Cannot query process handle-list storage.";
            storage_.resize(size);
            if (!InitializeProcThreadAttributeList(List(), 1, 0, &size))
                return LastWin32Problem();
            initialized_ = true;
            if (!UpdateProcThreadAttribute(List(), 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited.data(),
                                           inherited.size_bytes(), nullptr, nullptr))
                return LastWin32Problem();
            return std::nullopt;
        }
        [[nodiscard]] LPPROC_THREAD_ATTRIBUTE_LIST List() noexcept
        {
            return reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage_.data());
        }

      private:
        std::vector<std::byte> storage_;
        bool initialized_{};
    };
    std::variant<RunEnd, std::string> Run(const fs::path &exe, std::wstring command, const fs::path &directory,
                                          const std::stop_token stop, const WhileRunning &meanwhile = {})
    {
        auto opened = OpenStandardHandles(directory);
        if (auto *problem = std::get_if<std::string>(&opened))
            return std::move(*problem);
        const auto &standard = std::get<StandardHandles>(opened);
        HANDLE inherited[]{standard.output.Get(), standard.errors.Get(), standard.input.Get()};
        InheritedHandles attributes;
        if (auto problem = attributes.Limit(inherited))
            return std::move(*problem);
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdOutput = standard.output.Get();
        startup.StartupInfo.hStdError = standard.errors.Get();
        startup.StartupInfo.hStdInput = standard.input.Get();
        startup.lpAttributeList = attributes.List();
        const UniqueHandle job(CreateJobObjectW(nullptr, nullptr));
        if (!job)
            return LastWin32Problem();
        if (auto problem = KillOnClose(job))
            return std::move(*problem);
        PROCESS_INFORMATION process{};
        // Suspended until it is in the Job object, so not even its first instruction runs outside it.
        if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE,
                            CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                            &startup.StartupInfo, &process))
            return LastWin32Problem();
        const UniqueHandle processHandle(process.hProcess);
        const UniqueHandle threadHandle(process.hThread);
        if (!AssignProcessToJobObject(job.Get(), processHandle.Get()))
        {
            auto problem = LastWin32Problem();
            TerminateProcess(processHandle.Get(), 1);
            return problem;
        }
        if (ResumeThread(threadHandle.Get()) == static_cast<DWORD>(-1))
            return LastWin32Problem();
        return WaitForConverter(processHandle.Get(), job.Get(), stop, meanwhile);
    }
    // The .osu files directly inside the folder, in name order, or why there is nothing to convert.
    std::variant<std::vector<fs::path>, std::string> OsuFiles(const fs::path &folder)
    {
        std::vector<fs::path> files;
        std::error_code error;
        for (fs::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error))
        {
            auto extension = entry->path().extension().native();
            std::ranges::transform(extension, extension.begin(),
                                   [](const wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            std::error_code unknown;
            if (entry->is_regular_file(unknown) && extension == L".osu")
                files.push_back(entry->path());
        }
        if (error)
            return FileSystemProblem(error, folder);
        if (files.empty())
            return "The folder holds no .osu file: " + utf8::GenericPathToUtf8Lossy(folder);
        std::ranges::sort(files);
        return files;
    }
    std::variant<std::vector<fs::path>, std::string> OsuFiles(const std::vector<fs::path> &files)
    {
        return files;
    }
} // namespace

// Owned by the object and borrowed by its worker. The worker fills `charts` and the object reads it only
// after that worker's future is ready, so no lock is needed.
struct OsuImport::Session
{
    Capture stage; // Every converter output of this import; made by the scan, deleted with the session.
    fs::path songsRoot;
    // The converter's name list in the stage; empty when the charts keep the names in their files.
    fs::path names;
    // Parallel to the scan's difficulties; a failed difficulty keeps an empty chart.
    std::vector<ConvertedOsuChart> charts;
    std::vector<std::string> labels;
    std::stop_source cancel;
    // The worker writes it and the owner thread reads it while the step runs.
    std::mutex progressMutex;
    OsuImportProgress progress;

    void Report(const std::size_t done, const std::size_t total, std::wstring current)
    {
        const std::lock_guard lock(progressMutex);
        progress = {done, total, std::move(current)};
    }
};

namespace
{
    using Difficulty = OsuImportDifficulty;
    // Why a converter run gave no output, or nothing when it did.
    std::optional<std::string> RunProblem(const RunEnd &end, const fs::path &work)
    {
        if (end.kind == RunEnd::Kind::Cancelled)
            return "Cancelled.";
        if (end.kind == RunEnd::Kind::TimedOut)
            return "The converter did not finish within 10 minutes and was stopped.";
        if (end.code == 0)
            return std::nullopt;
        auto captured = ReadCapture(work / L"stderr");
        if (auto *problem = std::get_if<std::string>(&captured))
            return std::move(*problem);
        auto problem = std::get<CapturedText>(std::move(captured)).text;
        if (problem.empty())
            problem = "Converter failed (exit " + std::to_string(end.code) + ").";
        return problem;
    }
    // The last whole line "<folders read> <folders>" of the converter's progress file; nothing before the first.
    std::optional<std::pair<std::size_t, std::size_t>> FoldersRead(const fs::path &file)
    {
        const auto text = ReadWholeFile(file).value_or(std::string{});
        const auto end = text.rfind('\n');
        if (end == std::string::npos)
            return std::nullopt;
        const auto before = end == 0 ? std::string::npos : text.rfind('\n', end - 1);
        const auto start = before == std::string::npos ? 0 : before + 1;
        const auto line = std::string_view(text).substr(start, end - start);
        std::pair<std::size_t, std::size_t> read;
        const auto *const last = line.data() + line.size();
        const auto [space, first] = std::from_chars(line.data(), last, read.first);
        if (first != std::errc{} || space == last)
            return std::nullopt;
        if (std::from_chars(space + 1, last, read.second).ec != std::errc{})
            return std::nullopt;
        return read;
    }
    // Has the converter name the songs of the .osu files' folder, by its own rules: a list for a pack and for a folder
    // of several songs with a blank chart, none for any other. The songs beside a pack's folder tell how names are
    // written; they are read for a pack only, and the progress counts their folders. Why it could not, or nothing.
    std::optional<std::string> NameSongs(OsuImport::Session &session, const fs::path &programs, const fs::path &folder)
    {
        const auto work = session.stage.Path() / L"names";
        std::error_code error;
        fs::create_directories(work, error);
        if (error)
            return FileSystemProblem(error, work);
        const auto exe = programs / PackNamesProgram;
        const auto library = folder.parent_path();
        const auto list = work / L"names.txt", progress = work / L"progress.txt";
        const auto command = Quote(exe.native()) + L" --folder " + Quote(folder.native()) + L" --library " +
                             Quote(library.native()) + L" --list " + Quote(list.native()) + L" --progress " +
                             Quote(progress.native());
        auto ran = Run(exe, command, work, session.cancel.get_token(),
                       [&]
                       {
                           if (const auto read = FoldersRead(progress))
                               session.Report(read->first, read->second, library.filename().native());
                       });
        if (auto *problem = std::get_if<std::string>(&ran))
            return std::move(*problem);
        if (auto problem = RunProblem(std::get<RunEnd>(ran), work))
            return problem;
        if (fs::exists(list, error))
            session.names = list;
        return error ? std::optional{FileSystemProblem(error, list)} : std::nullopt;
    }
    // The name list leaves the chart out of the import.
    struct LeftOut
    {
    };
    using Conversion = std::variant<ConvertedOsuChart, LeftOut, std::string>;
    // Runs the converter on one .osu in its own subfolder of the session and checks what it wrote. The converter
    // writes three files there and nothing into the osu! folder.
    Conversion Convert(OsuImport::Session &session, const fs::path &exe, const fs::path &map, const fs::path &work)
    {
        const auto output = work / L"files";
        std::error_code error;
        fs::create_directories(output, error);
        if (error)
            return FileSystemProblem(error, output);
        auto command =
            Quote(exe.native()) + L" --input " + Quote(map.native()) + L" --output-dir " + Quote(output.native());
        if (!session.names.empty())
            command += L" --names " + Quote(session.names.native());
        auto ran = Run(exe, command, work, session.cancel.get_token());
        if (auto *problem = std::get_if<std::string>(&ran))
            return std::move(*problem);
        const auto &end = std::get<RunEnd>(ran);
        if (end.kind == RunEnd::Kind::Exited && end.code == LeftOutCode)
            return LeftOut{};
        if (auto problem = RunProblem(end, work))
            return std::move(*problem);
        auto captured = ReadCapture(work / L"stdout");
        if (auto *problem = std::get_if<std::string>(&captured))
            return std::move(*problem);
        auto validated = ValidateConvertedOsuResult(std::get<CapturedText>(captured).text, output);
        if (auto *problem = std::get_if<std::string>(&validated))
            return std::move(*problem);
        auto &chart = std::get<ConvertedOsuChart>(validated);
        chart.sourceFolder = map.parent_path();
        return std::move(chart);
    }
    // What the list shows of a converted chart: whether Songs can take it.
    decltype(Difficulty::state) PlacementState(const fs::path &songsRoot, const ConvertedOsuChart &chart)
    {
        const auto plan = PlanOsuPlacement(songsRoot, chart);
        if (const auto *problem = std::get_if<std::string>(&plan))
            return Difficulty::Failed{*problem};
        if (std::get<OsuPlacement>(plan).chartExists)
            return Difficulty::AlreadyImported{};
        return Difficulty::Ready{};
    }
    // The list's row of a file that cannot be imported.
    Difficulty FailedDifficulty(OsuImport::Session &session, const fs::path &map, std::string problem)
    {
        session.charts.emplace_back();
        return {map, std::nullopt, Difficulty::Failed{std::move(problem)}};
    }
    // The list's row of a file, or nothing for one the name list leaves out. `work` is this file's own folder.
    std::optional<Difficulty> ConvertDifficulty(OsuImport::Session &session, const fs::path &exe, const fs::path &map,
                                                const fs::path &work)
    {
        auto converted = Convert(session, exe, map, work);
        if (std::holds_alternative<LeftOut>(converted))
            return std::nullopt;
        if (auto *problem = std::get_if<std::string>(&converted))
            return FailedDifficulty(session, map, std::move(*problem));
        Difficulty row;
        row.source = map;
        auto chart = std::get<ConvertedOsuChart>(std::move(converted));
        row.chart = Difficulty::Chart{chart.pattern.name,
                                      chart.pattern.makers.empty() ? std::string{} : chart.pattern.makers.front().name,
                                      {}};
        row.state = PlacementState(session.songsRoot, chart);
        session.charts.push_back(std::move(chart));
        return row;
    }
    // Whether two charts say they are of the same song.
    bool SameSong(const MusicDocument &left, const MusicDocument &right)
    {
        return left.names == right.names && left.artists == right.artists;
    }
    // Charts of several songs are told apart by their songs' names too: a pack's charts are often all named after it.
    void LabelDifficulties(OsuImport::Session &session, std::vector<Difficulty> &difficulties)
    {
        const auto first = std::ranges::find_if(difficulties, [](const Difficulty &row) { return row.chart.has_value(); });
        const auto firstIndex = static_cast<std::size_t>(std::distance(difficulties.begin(), first));
        bool severalSongs = false;
        for (std::size_t index = firstIndex; index < difficulties.size(); ++index)
            if (difficulties[index].chart && !SameSong(session.charts[index].music, session.charts[firstIndex].music))
                severalSongs = true;
        for (std::size_t index = 0; index < difficulties.size(); ++index)
        {
            auto &row = difficulties[index];
            const auto &names = session.charts[index].music.names;
            if (severalSongs && row.chart && !names.empty())
                row.chart->song = names.front();
            session.labels.push_back(row.chart ? row.chart->Label() : utf8::GenericPathToUtf8Lossy(row.source.filename()));
        }
    }
    OsuImportScan Scan(OsuImport::Session &session, const OsuImportSource &source, const fs::path &programs)
    {
        PhantomCore::BackgroundWork work("convert .osu files");
        const auto failed = [&work](std::string problem) -> OsuImportScan {
            work.Failed();
            return problem;
        };
        if (auto problem = session.stage.Create())
            return failed(std::move(*problem));
        auto listed = std::visit([](const auto &from) { return OsuFiles(from); }, source);
        if (auto *problem = std::get_if<std::string>(&listed))
            return failed(std::move(*problem));
        const auto &maps = std::get<std::vector<fs::path>>(listed);
        // Without the names nothing is converted, so no pack comes in under the pack's name unnoticed.
        const auto unnamed = NameSongs(session, programs, maps.front().parent_path());
        std::vector<Difficulty> difficulties;
        // Cancel is checked before every file and ends the converter that is running.
        for (std::size_t index = 0; index < maps.size(); ++index)
        {
            session.Report(index, maps.size(), maps[index].filename().native());
            if (session.cancel.stop_requested())
                break;
            if (auto row = unnamed ? FailedDifficulty(session, maps[index], *unnamed)
                                   : ConvertDifficulty(session, programs / ConverterProgram, maps[index],
                                                       session.stage.Path() / std::to_wstring(index)))
                difficulties.push_back(std::move(*row));
        }
        if (session.cancel.stop_requested())
        {
            work.Cancelled();
            return OsuScanCancelled{};
        }
        LabelDifficulties(session, difficulties);
        session.Report(maps.size(), maps.size(), {});
        return difficulties;
    }
    OsuImportResult Place(OsuImport::Session &session, const std::vector<std::size_t> &chosen)
    {
        PhantomCore::BackgroundWork work("place converted charts");
        OsuImportResult result;
        bool cancelled = false;
        // Cancel is checked between difficulties, so a song folder is never left half copied.
        for (std::size_t done = 0; done < chosen.size(); ++done)
        {
            const auto index = chosen[done];
            const auto label = index < session.labels.size() ? session.labels[index] : std::string{"?"};
            const auto wideLabel = song_select::DecodeDisplayText(label);
            session.Report(done, chosen.size(), wideLabel);
            if (session.cancel.stop_requested())
            {
                cancelled = true;
                break;
            }
            const auto fail = [&](const std::string_view problem) {
                result.failures += label + ": " + std::string(problem) + "\n";
            };
            if (index >= session.charts.size())
            {
                fail("No such difficulty.");
                continue;
            }
            const auto &chart = session.charts[index];
            const auto placed = PlaceConvertedOsuChart(session.songsRoot, chart);
            if (const auto *problem = std::get_if<std::string>(&placed))
            {
                fail(*problem);
                continue;
            }
            if (!result.firstPlaced)
            {
                const auto &placement = std::get<OsuPlacement>(placed);
                result.firstPlaced = OsuImportResult::PlacedChart{placement.musicFile, placement.patternFile};
            }
            if (chart.slowTempoPoints != 0)
                result.differences += label + ": BPM < 15 x " + std::to_string(chart.slowTempoPoints) + "\n";
        }
        if (cancelled)
            work.Cancelled();
        else if (!result.failures.empty())
            work.Failed();
        return result;
    }
    // Why the folder dialog failed, as the import reports it.
    std::string DialogProblem(const HRESULT result)
    {
        return "Cannot open the osu! folder dialog (" + std::to_string(result) + ").";
    }
} // namespace

std::variant<std::optional<std::filesystem::path>, std::string> SelectOsuFolder(const TextCatalog &texts)
{
    auto chosen = AskForFolder(std::wstring(MusicSelect(texts).convertOsu));
    if (const auto *code = std::get_if<long>(&chosen))
        return DialogProblem(*code);
    return std::get<std::optional<fs::path>>(std::move(chosen));
}

OsuImport::OsuImport(const BuiltInAssets &assets)
    : OsuImport(assets.UserAssetRoot() / L"Submodules")
{
}
OsuImport::OsuImport(fs::path programs) : programs_(std::move(programs))
{
}
// The futures below wait for their workers when they are destroyed; cancelling first ends a running converter, so
// that wait is one wait slice rather than the rest of a conversion (risk report item 9).
OsuImport::~OsuImport()
{
    Cancel();
}
void OsuImport::Cancel() noexcept
{
    if (session_)
        static_cast<void>(session_->cancel.request_stop());
}
std::optional<OsuImportProgress> OsuImport::Progress() const
{
    if (!Busy() || !session_)
        return {};
    const std::lock_guard lock(session_->progressMutex);
    return session_->progress;
}

void OsuImport::StartScan(OsuImportSource source, std::filesystem::path songsRoot)
{
    if (Busy())
        FailContract("An osu! import is already running.");
    session_ = std::make_unique<Session>();
    session_->songsRoot = std::move(songsRoot);
    session_->Report(0, 0, {});
    scan_ = std::async(std::launch::async,
                       [&session = *session_, source = std::move(source), programs = programs_]
                       { return Scan(session, source, programs); });
}
std::optional<OsuImportScan> OsuImport::PollScan()
{
    if (!scan_.valid() || scan_.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
        return {};
    auto scan = scan_.get();
    // Cancelled after its last file and before this poll: the list is not shown, since the session places nothing more.
    if (session_->cancel.stop_requested())
        return OsuScanCancelled{};
    return scan;
}
void OsuImport::StartPlacement(std::vector<std::size_t> chosen)
{
    if (Busy() || !session_)
        FailContract("An osu! import can place difficulties only after its scan finished.");
    session_->Report(0, chosen.size(), {});
    placement_ = std::async(std::launch::async,
                            [&session = *session_, chosen = std::move(chosen)] { return Place(session, chosen); });
}
std::optional<OsuImportResult> OsuImport::PollPlacement()
{
    if (!placement_.valid() || placement_.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
        return {};
    auto result = placement_.get();
    session_.reset(); // The converter outputs are no longer needed.
    return result;
}
void OsuImport::Discard() noexcept
{
    if (!Busy())
        session_.reset();
}

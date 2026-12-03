#include "EditorOsuImport.h"
#include "OsuImportValidation.h"
#include "SongSelectionText.h"
#include "Texts/GameScene/MusicSelectScene/MusicSelectTexts.h"
#include "YOUMUAssets.h"
#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cwctype>
#include <fstream>
#include <memory>
#include <mutex>
#include <shobjidl.h>
#include <stdexcept>
#include <stop_token>
#include <system_error>
#include <variant>
#include <vector>
#include <wrl/client.h>

namespace
{
    namespace fs = std::filesystem;
    class Handle final
    {
      public:
        explicit Handle(HANDLE value) : value_(value)
        {
            if (!value || value == INVALID_HANDLE_VALUE)
                throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        }
        ~Handle()
        {
            CloseHandle(value_);
        }
        Handle(const Handle &) = delete;
        Handle &operator=(const Handle &) = delete;
        HANDLE Get() const noexcept
        {
            return value_;
        }

      private:
        HANDLE value_;
    };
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
    class Capture final
    {
      public:
        Capture()
        {
            const auto parent = fs::temp_directory_path();
            const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
            for (int retry = 0; retry < 100; ++retry)
            {
                path = parent / (L"YOUMU-osu-" + std::to_wstring(nonce) + L"-" + std::to_wstring(retry));
                if (fs::create_directory(path))
                    return;
            }
            throw std::runtime_error("Cannot create converter output capture.");
        }
        ~Capture()
        {
            std::error_code ignored;
            fs::remove_all(path, ignored);
        }
        Capture(const Capture &) = delete;
        Capture &operator=(const Capture &) = delete;
        fs::path path;
    };
    std::string ReadCapture(const fs::path &path)
    {
        const auto size = fs::file_size(path);
        if (size > 16 * 1024 * 1024)
            throw std::runtime_error("Converter output exceeds 16 MiB.");
        std::ifstream input(path, std::ios::binary);
        std::string text(static_cast<std::size_t>(size), '\0');
        if (!input.read(text.data(), static_cast<std::streamsize>(text.size())))
            throw std::runtime_error("Cannot read converter output.");
        return text;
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
    // (or the game, if the game ends first).
    void KillOnClose(const Handle &job)
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(job.Get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
    }
    // Waits for the converter in short slices, so Cancel and the time limit act within one slice.
    RunEnd WaitForConverter(const HANDLE process, const HANDLE job, const std::stop_token stop)
    {
        constexpr DWORD SliceMilliseconds = 50;
        const auto deadline = std::chrono::steady_clock::now() + EditorOsuImport::ConverterTimeLimit;
        for (;;)
        {
            const DWORD waited = WaitForSingleObject(process, SliceMilliseconds);
            if (waited == WAIT_OBJECT_0)
                break;
            if (waited != WAIT_TIMEOUT)
                throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
            const bool cancelled = stop.stop_requested();
            if (!cancelled && std::chrono::steady_clock::now() < deadline)
                continue;
            TerminateJobObject(job, 1);
            static_cast<void>(WaitForSingleObject(process, 5000));
            return {cancelled ? RunEnd::Kind::Cancelled : RunEnd::Kind::TimedOut, 1};
        }
        DWORD code{};
        if (!GetExitCodeProcess(process, &code))
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        return {RunEnd::Kind::Exited, code};
    }
    RunEnd Run(const fs::path &exe, std::wstring command, const fs::path &directory, const std::stop_token stop)
    {
        SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        const Handle output(CreateFileW((directory / L"stdout").c_str(), GENERIC_WRITE, FILE_SHARE_READ, &security,
                                  CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        const Handle errors(CreateFileW((directory / L"stderr").c_str(), GENERIC_WRITE, FILE_SHARE_READ, &security,
                                  CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        const Handle input(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, 0,
                                 nullptr));
        SIZE_T size{};
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        if (!size || GetLastError() != ERROR_INSUFFICIENT_BUFFER)
            throw std::runtime_error("Cannot query process handle-list storage.");
        std::vector<std::byte> storage(size);
        auto *attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!attributes || !InitializeProcThreadAttributeList(attributes, 1, 0, &size))
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        const auto cleanup = std::unique_ptr<_PROC_THREAD_ATTRIBUTE_LIST, decltype(&DeleteProcThreadAttributeList)>(
            attributes, DeleteProcThreadAttributeList);
        HANDLE inherited[]{output.Get(), errors.Get(), input.Get()};
        if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited),
                                       nullptr, nullptr))
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdOutput = output.Get();
        startup.StartupInfo.hStdError = errors.Get();
        startup.StartupInfo.hStdInput = input.Get();
        startup.lpAttributeList = attributes;
        const Handle job(CreateJobObjectW(nullptr, nullptr));
        KillOnClose(job);
        PROCESS_INFORMATION process{};
        // Suspended until it is in the Job object, so not even its first instruction runs outside it.
        if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE,
                            CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                            &startup.StartupInfo, &process))
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        const Handle processHandle(process.hProcess), threadHandle(process.hThread);
        if (!AssignProcessToJobObject(job.Get(), processHandle.Get()))
        {
            const auto error = GetLastError();
            TerminateProcess(processHandle.Get(), 1);
            throw std::system_error(static_cast<int>(error), std::system_category());
        }
        if (ResumeThread(threadHandle.Get()) == static_cast<DWORD>(-1))
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        return WaitForConverter(processHandle.Get(), job.Get(), stop);
    }
    std::string Utf8(const fs::path &path)
    {
        const auto text = path.generic_u8string();
        return {reinterpret_cast<const char *>(text.data()), text.size()};
    }
    // The .osu files directly inside the folder, in name order.
    std::vector<fs::path> OsuFiles(const fs::path &folder)
    {
        std::vector<fs::path> files;
        for (const auto &entry : fs::directory_iterator(folder))
        {
            auto extension = entry.path().extension().native();
            std::ranges::transform(extension, extension.begin(),
                                   [](const wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            if (entry.is_regular_file() && extension == L".osu")
                files.push_back(entry.path());
        }
        std::ranges::sort(files);
        return files;
    }
    // COM for the folder dialog. A thread that already uses another apartment model keeps its own.
    class ComApartment final
    {
      public:
        ComApartment() : initialized_(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {}
        ~ComApartment()
        {
            if (initialized_)
                CoUninitialize();
        }
        ComApartment(const ComApartment &) = delete;
        ComApartment &operator=(const ComApartment &) = delete;

      private:
        bool initialized_;
    };
    void RequireDialog(const HRESULT result)
    {
        if (FAILED(result))
            throw std::runtime_error("Cannot open the osu! folder dialog (" + std::to_string(result) + ").");
    }
} // namespace

// Owned by the object and borrowed by its worker. The worker fills `charts` and the object reads it only
// after that worker's future is ready, so no lock is needed.
struct EditorOsuImport::Session
{
    Capture stage; // Every converter output of this import; deleted with the session.
    fs::path songsRoot;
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
        auto problem = ReadCapture(work / L"stderr");
        if (problem.empty())
            problem = "Converter failed (exit " + std::to_string(end.code) + ").";
        return problem;
    }
    // Runs the converter on one .osu in its own subfolder of the session and checks what it wrote. The converter
    // writes three files there and nothing into the osu! folder.
    std::variant<ConvertedOsuChart, std::string> Convert(EditorOsuImport::Session &session, const fs::path &exe,
                                                         const fs::path &map, const fs::path &work)
    {
        const auto output = work / L"files";
        fs::create_directories(output);
        const auto command =
            Quote(exe.native()) + L" --input " + Quote(map.native()) + L" --output-dir " + Quote(output.native());
        if (auto problem = RunProblem(Run(exe, command, work, session.cancel.get_token()), work))
            return std::move(*problem);
        auto validated = ValidateConvertedOsuResult(ReadCapture(work / L"stdout"), output);
        if (auto *const chart = std::get_if<ConvertedOsuChart>(&validated))
            chart->sourceFolder = map.parent_path();
        return validated;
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
    Difficulty ConvertDifficulty(EditorOsuImport::Session &session, const fs::path &exe, const fs::path &map)
    {
        Difficulty row;
        row.source = map;
        const auto index = session.charts.size();
        session.charts.emplace_back();
        session.labels.push_back(Utf8(map.filename()));
        try
        {
            auto converted = Convert(session, exe, map, session.stage.path / std::to_wstring(index));
            if (auto *problem = std::get_if<std::string>(&converted))
            {
                row.state = Difficulty::Failed{std::move(*problem)};
                return row;
            }
            auto chart = std::get<ConvertedOsuChart>(std::move(converted));
            row.name = chart.pattern.name;
            row.maker = chart.pattern.makers.empty() ? std::string{} : chart.pattern.makers.front();
            row.state = PlacementState(session.songsRoot, chart);
            session.labels.back() = row.name;
            session.charts.back() = std::move(chart);
        }
        catch (const std::exception &error)
        {
            row.state = Difficulty::Failed{error.what()};
        }
        return row;
    }
    OsuImportScan Scan(EditorOsuImport::Session &session, const fs::path &folder, const fs::path &exe)
    {
        PhantomCore::BackgroundWork work("convert osu! folder");
        try
        {
            const auto maps = OsuFiles(folder);
            if (maps.empty())
            {
                work.Failed();
                return "The folder holds no .osu file: " + Utf8(folder);
            }
            std::vector<Difficulty> difficulties;
            // Cancel is checked before every file and ends the converter that is running.
            for (const auto &map : maps)
            {
                session.Report(difficulties.size(), maps.size(), map.filename().native());
                if (session.cancel.stop_requested())
                    break;
                difficulties.push_back(ConvertDifficulty(session, exe, map));
            }
            if (session.cancel.stop_requested())
            {
                work.Cancelled();
                return OsuScanCancelled{};
            }
            session.Report(maps.size(), maps.size(), {});
            return difficulties;
        }
        catch (const std::exception &error)
        {
            work.Failed();
            return std::string(error.what());
        }
    }
    EditorOsuImportResult Place(EditorOsuImport::Session &session, const std::vector<std::size_t> &chosen)
    {
        PhantomCore::BackgroundWork work("place converted charts");
        EditorOsuImportResult result;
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
            // A refusal comes back as the result; a file system or write failure is thrown.
            try
            {
                const auto &chart = session.charts.at(index);
                const auto placed = PlaceConvertedOsuChart(session.songsRoot, chart);
                if (const auto *problem = std::get_if<std::string>(&placed))
                {
                    fail(*problem);
                    continue;
                }
                result.changed = true;
                if (chart.slowTempoPoints != 0)
                    result.differences += label + ": BPM < 15 x " + std::to_string(chart.slowTempoPoints) + "\n";
            }
            catch (const std::exception &error)
            {
                fail(error.what());
            }
        }
        if (cancelled)
            work.Cancelled();
        else if (!result.failures.empty())
            work.Failed();
        return result;
    }
} // namespace

std::optional<std::filesystem::path> SelectOsuFolder(const TextCatalog &texts)
{
    const ComApartment apartment;
    Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
    RequireDialog(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)));
    DWORD options{};
    RequireDialog(dialog->GetOptions(&options));
    RequireDialog(dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST |
                                     FOS_NOCHANGEDIR));
    RequireDialog(dialog->SetTitle(std::wstring(MusicSelect(texts).convertOsu).c_str()));
    const auto shown = dialog->Show(GetActiveWindow());
    if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED))
        return {};
    RequireDialog(shown);
    Microsoft::WRL::ComPtr<IShellItem> item;
    RequireDialog(dialog->GetResult(&item));
    PWSTR raw{};
    RequireDialog(item->GetDisplayName(SIGDN_FILESYSPATH, &raw));
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> text(raw, &CoTaskMemFree);
    return fs::path(text.get());
}

EditorOsuImport::EditorOsuImport(const BuiltInAssets &assets)
    : converter_(assets.UserAssetRoot() / L"Submodules" / L"OsuTaikoConverter.exe")
{
}
// The futures below wait for their workers when they are destroyed; cancelling first ends a running converter, so
// that wait is one wait slice rather than the rest of a conversion (risk report item 9).
EditorOsuImport::~EditorOsuImport()
{
    Cancel();
}
void EditorOsuImport::Cancel() noexcept
{
    if (session_)
        static_cast<void>(session_->cancel.request_stop());
}
std::optional<OsuImportProgress> EditorOsuImport::Progress() const
{
    if (!Busy() || !session_)
        return {};
    const std::lock_guard lock(session_->progressMutex);
    return session_->progress;
}

void EditorOsuImport::StartScan(std::filesystem::path folder, std::filesystem::path songsRoot)
{
    if (Busy())
        throw std::logic_error("An osu! import is already running.");
    session_ = std::make_unique<Session>();
    session_->songsRoot = std::move(songsRoot);
    session_->Report(0, 0, {});
    scan_ = std::async(std::launch::async,
                       [&session = *session_, folder = std::move(folder), exe = converter_]
                       { return Scan(session, folder, exe); });
}
std::optional<OsuImportScan> EditorOsuImport::PollScan()
{
    if (!scan_.valid() || scan_.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
        return {};
    try
    {
        return scan_.get();
    }
    catch (const std::exception &error)
    {
        return OsuImportScan{std::string(error.what())};
    }
}
void EditorOsuImport::StartPlacement(std::vector<std::size_t> chosen)
{
    if (Busy() || !session_)
        throw std::logic_error("An osu! import can place difficulties only after its scan finished.");
    session_->Report(0, chosen.size(), {});
    placement_ = std::async(std::launch::async,
                            [&session = *session_, chosen = std::move(chosen)] { return Place(session, chosen); });
}
std::optional<EditorOsuImportResult> EditorOsuImport::PollPlacement()
{
    if (!placement_.valid() || placement_.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
        return {};
    EditorOsuImportResult result;
    try
    {
        result = placement_.get();
    }
    catch (const std::exception &error)
    {
        result = {.failures = error.what()};
    }
    session_.reset(); // The converter outputs are no longer needed.
    return result;
}
void EditorOsuImport::Discard() noexcept
{
    if (!Busy())
        session_.reset();
}

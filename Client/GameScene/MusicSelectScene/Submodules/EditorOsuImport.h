#pragma once
#include <chrono>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class BuiltInAssets;

class TextCatalog;

// Folder dialog for an osu! song folder (the folder that holds the .osu files and their audio).
std::optional<std::filesystem::path> SelectOsuFolder(const TextCatalog &texts);

// One .osu file of the chosen folder, after the converter and the playability checks ran on it.
struct OsuImportDifficulty
{
    enum class State
    {
        Ready,           // Converted and playable; it can be placed into Songs.
        AlreadyImported, // Its chart set folder already exists in Songs.
        Failed,          // `problem` says why it cannot be imported.
    };
    std::filesystem::path source; // The .osu file.
    std::string name, maker;      // UTF-8, from the converted chart; empty when conversion failed.
    State state{State::Failed};
    std::string problem; // UTF-8 converter or validation message.
};
struct OsuImportScan
{
    bool success{};
    std::string message; // Why the folder could not be read at all.
    std::vector<OsuImportDifficulty> difficulties;
    bool cancelled{};    // The user cancelled; nothing is listed and nothing reached Songs.
};
struct EditorOsuImportResult
{
    bool success{};      // Every chosen difficulty reached Songs.
    bool changed{};      // At least one did, so the song list must be read again.
    std::string message; // One line per difficulty that failed.
    std::string differences; // One line per placed difficulty that may differ from its osu! map.
    bool cancelled{};    // Stopped by the user after the difficulty being placed then.
};
// What a running import has done: .osu files converted, or chosen difficulties placed into Songs.
struct OsuImportProgress
{
    std::size_t done{};
    std::size_t total{};
    std::wstring current; // The file being converted or the difficulty being placed; empty between them.
};

// Imports an osu! song folder in two background steps with the user's choice between them:
// a scan converts every .osu into a private temporary folder and checks it, then the chosen
// difficulties are placed into Songs. The osu! folder itself is only read.
// Workers own copied paths, their child processes and the temporary folder, never Scene/audio/UI objects.
// Each converter runs in a kill-on-close Job object: Cancel or the time limit ends it at once, and it never outlives
// the game. Destruction cancels first, so the wait for the workers is a few milliseconds, never a converter's run.
class EditorOsuImport final
{
  public:
    // A converter that has not finished one .osu file in this time is stopped and that file fails (user 11-30).
    static constexpr std::chrono::minutes ConverterTimeLimit{10};

    // The converter is an external program kept under the user asset root: Client/Assets/Submodules in the
    // repository and Asset/Submodules beside the EXE in a deployment. assets is read only here.
    explicit EditorOsuImport(const BuiltInAssets &assets);
    ~EditorOsuImport();
    void StartScan(std::filesystem::path folder, std::filesystem::path songsRoot);
    std::optional<OsuImportScan> PollScan();
    // Indices into the difficulties of the finished scan; only Ready ones may be chosen.
    void StartPlacement(std::vector<std::size_t> chosen);
    std::optional<EditorOsuImportResult> PollPlacement();
    // Forgets the finished scan and deletes its temporary folder. No job may be running.
    void Discard() noexcept;
    // Stops the running step: a scan ends its converter now and lists nothing, a placement stops after the
    // difficulty it is copying. The step still reports through PollScan/PollPlacement, marked cancelled.
    void Cancel() noexcept;
    // The running step, or nothing when no step runs.
    [[nodiscard]] std::optional<OsuImportProgress> Progress() const;
    [[nodiscard]] bool Busy() const noexcept
    {
        return scan_.valid() || placement_.valid();
    }
    // One import's temporary folder and converted charts; defined with the workers.
    struct Session;

  private:
    std::filesystem::path converter_;
    // Owned here; the running step's worker borrows it. It outlives that worker: the futures below are
    // destroyed first and wait for it (std::async), and it is replaced or reset only while no step runs.
    std::unique_ptr<Session> session_;
    std::future<OsuImportScan> scan_;
    std::future<EditorOsuImportResult> placement_;
};

#pragma once
#include <chrono>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

class BuiltInAssets;

class TextCatalog;

// Folder dialog for an osu! song folder (the folder that holds the .osu files and their audio): the chosen folder,
// nothing when the user cancelled, or why the dialog failed (UTF-8).
std::variant<std::optional<std::filesystem::path>, std::string> SelectOsuFolder(const TextCatalog &texts);

// One .osu file of the import, after the converter and the playability checks ran on it.
struct OsuImportDifficulty
{
    struct Ready {};           // Converted and playable; it can be placed into Songs.
    struct AlreadyImported {}; // Its chart set folder already exists in Songs.
    struct Failed              // It cannot be imported.
    {
        std::string problem; // UTF-8 converter or validation message.
    };
    // The converted chart's name and first maker (UTF-8, either may be empty).
    struct Chart
    {
        std::string name, maker;
        // Its song's name when the import holds charts of more than one song (a pack), whose charts may all be named
        // alike; empty otherwise.
        std::string song;

        // What the list and the messages call it: "Song [Chart]", or the chart's name alone.
        [[nodiscard]] std::string Label() const
        {
            return song.empty() ? name : song + " [" + name + "]";
        }
    };
    std::filesystem::path source; // The .osu file.
    std::optional<Chart> chart;   // None when conversion failed.
    std::variant<Failed, Ready, AlreadyImported> state;

    [[nodiscard]] bool IsReady() const noexcept { return std::holds_alternative<Ready>(state); }
    [[nodiscard]] bool IsAlreadyImported() const noexcept { return std::holds_alternative<AlreadyImported>(state); }
    // Why it cannot be imported, or null when it converted.
    [[nodiscard]] const std::string *Problem() const noexcept
    {
        const auto *failed = std::get_if<Failed>(&state);
        return failed == nullptr ? nullptr : &failed->problem;
    }
};
// What an import reads: every .osu file directly in a folder, or these .osu files of one folder.
using OsuImportSource = std::variant<std::filesystem::path, std::vector<std::filesystem::path>>;
// How a scan ended: the source's difficulties, why it could not be read at all (UTF-8), or the user's cancel
// (nothing is listed and nothing reached Songs).
struct OsuScanCancelled {};
using OsuImportScan = std::variant<std::vector<OsuImportDifficulty>, std::string, OsuScanCancelled>;
// What a placement did. It succeeded when nothing failed; one the user stopped placed only what came before.
struct OsuImportResult
{
    // A difficulty that reached Songs: its song's YMM and its YMP.
    struct PlacedChart
    {
        std::filesystem::path music, pattern;
    };
    // The first chosen difficulty (in the list's order) that reached Songs; song select focuses it. None when nothing
    // was placed.
    std::optional<PlacedChart> firstPlaced;
    std::string failures;    // One line per difficulty that failed.
    std::string differences; // One line per placed difficulty that may differ from its osu! map.

    // At least one difficulty reached Songs, so the song list must be read again.
    [[nodiscard]] bool Changed() const noexcept { return firstPlaced.has_value(); }
};
// What a running import has done: folders read for the names of a pack's songs, .osu files converted, or chosen
// difficulties placed into Songs.
struct OsuImportProgress
{
    std::size_t done{};
    std::size_t total{};
    // The folder whose folders are read, the file being converted or the difficulty being placed; empty between them.
    std::wstring current;
};

// Imports .osu files (OsuImportSource) in two background steps with the user's choice between them:
// a scan converts every .osu into a private temporary folder and checks it, then the chosen
// difficulties are placed into Songs. The .osu files and their folder are only read.
// The songs of an osu! pack are named by the converter's guess, for which it reads the folders beside the pack's.
// Workers own copied paths, their child processes and the temporary folder, never Scene/audio/UI objects.
// Each converter runs in a kill-on-close Job object: Cancel or the time limit ends it at once, and it never outlives
// the game. Destruction cancels first, so the wait for the workers is a few milliseconds, never a converter's run.
class OsuImport final
{
  public:
    // A converter that has not finished one .osu file in this time is stopped and that file fails (user 11-30).
    static constexpr std::chrono::minutes ConverterTimeLimit{10};

    // The converter is an external program kept under the user asset root: Client/Assets/Submodules in the
    // repository and Asset/Submodules beside the EXE in a deployment. assets is read only here.
    explicit OsuImport(const BuiltInAssets &assets);
    // The folder that holds the converter's programs. One that is not there fails the difficulties that need it.
    explicit OsuImport(std::filesystem::path programs);
    ~OsuImport();
    void StartScan(OsuImportSource source, std::filesystem::path songsRoot);
    std::optional<OsuImportScan> PollScan();
    // Indices into the difficulties of the finished scan; only Ready ones may be chosen.
    void StartPlacement(std::vector<std::size_t> chosen);
    std::optional<OsuImportResult> PollPlacement();
    // Forgets the finished scan and deletes its temporary folder. No job may be running.
    void Discard() noexcept;
    // Stops the running step: a scan ends its converter now and lists nothing, a placement stops after the
    // difficulty it is copying. The step still reports through PollScan/PollPlacement.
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
    std::filesystem::path programs_;
    // Owned here; the running step's worker borrows it. It outlives that worker: the futures below are
    // destroyed first and wait for it (std::async), and it is replaced or reset only while no step runs.
    std::unique_ptr<Session> session_;
    std::future<OsuImportScan> scan_;
    std::future<OsuImportResult> placement_;
};
